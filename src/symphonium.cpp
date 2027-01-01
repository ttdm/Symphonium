#include "symphonium.h"
#include "ui_symphonium.h"
#include "displaystudio.h"
#include "instrument.h"
#include "librarypanel.h"
#include "preferences.h"
#include "reviewpanel.h"
#include "theme.h"
#include "widgets.h"

#include <QButtonGroup>
#include <QActionGroup>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDesktopServices>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QTimeEdit>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <cmath>

static const QColor noDevice(0x8A, 0x87, 0x80), someDevices(0xF5, 0xA6, 0x23), allDevices(0x4C, 0xAF, 0x50);

Symphonium::Symphonium(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::Symphonium)
{
    //before the widgets, that show the options
    manager.options.loadConfig();
    manager.applyOptions();
    manager.notifyAboutSessions = [this](const QString &text) { messages->add(text, QString(), {}, true); };
    manager.notify = [this](const QString &text) {
        showMessage(text, tr("MIDI devices..."), [this]() { showPreferences(Preferences::Midi); });
    };

    ui->setupUi(this);
    setWindowTitle("Symphonium");
    addActions({ui->actionAdd_File_To_Lib, ui->actionAdd_Folder_To_Lib, ui->actionPreferences, ui->actionPlay_Pause, ui->actionStop,
                ui->actionSkip_Back, ui->actionSkip_Fwd, ui->actionLibrary_Panel, ui->actionFull_Screen}); //the shortcuts also work without the menu bar

    messages = new MessageBar;
    library = new LibraryPanel(manager.options);
    displayArea = new DisplayArea;
    displayArea->setObjectName("displayArea");
    splitter = new QSplitter;
    splitter->setHandleWidth(1);
    splitter->setChildrenCollapsible(false);
    studio = new DisplayStudio(manager);
    studio->hide();
    splitter->addWidget(studio);
    splitter->addWidget(library);
    reviewPanel = new ReviewPanel(manager, displayArea);
    splitter->addWidget(reviewPanel);
    splitter->setStretchFactor(2, 1);
    splitter->setSizes({300, 270, 900});

    QVBoxLayout *layout = new QVBoxLayout(ui->centralwidget);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(createTopBar());
    layout->addWidget(createPlayBar());
    layout->addWidget(messages);
    layout->addWidget(splitter, 1);
    layout->addWidget(createBottomBar());
    settingsPanel = createSettingsPanel();
    createWelcome();

    resize(1200, 800);
    if (!manager.options.windowGeometry.isEmpty()) restoreGeometry(manager.options.windowGeometry);

    ui->actionShow_Measures->setChecked(manager.options.showMeasures);
    ui->actionShow_Octaves->setChecked(manager.options.showOctaves);
    ui->actionLibrary_Panel->setChecked(manager.options.showLibrary);
    updateSidePanel();
    connect(new QShortcut(QKeySequence(Qt::Key_Escape), this), &QShortcut::activated, this, [this]() { if (isFullScreen()) on_actionFull_Screen_triggered(false); });

    connect(studio, &DisplayStudio::closed, this, [this]() { openStudio(false); });
    connect(studio, &DisplayStudio::visibleTimeChosen, settingsPanel->findChild<QDoubleSpinBox *>("visibleTime"), &QDoubleSpinBox::setValue);
    connect(library, &LibraryPanel::songSelected, this, &Symphonium::selectSong);
    connect(library, &LibraryPanel::contentChanged, this, &Symphonium::updateWelcome);
    connect(library, &LibraryPanel::message, this, &Symphonium::showMessage);
    library->reload(true);

    manager.takeReviewed = [this]() { takeReviewed(); };
    connect(reviewPanel, &ReviewPanel::replay, this, &Symphonium::replay);

    connectDevices();

    saveTimer = new QTimer(this);
    saveTimer->setSingleShot(true);
    saveTimer->setInterval(1000);
    connect(saveTimer, &QTimer::timeout, this, &Symphonium::save);

    //create a timer fonction to make the app work periodically.
    QTimer *timer = new QTimer(this);
    connect(timer, SIGNAL(timeout()), this, SLOT(update()));
    timer->start(4); //update at 250Hz.
}

Symphonium::~Symphonium()
{
    delete ui;
}

// ---- Creation of the window ----

QToolButton *Symphonium::toolButton(QAction *action, int icon, const QString &name)
{
    QToolButton *button = new QToolButton;
    button->setObjectName(name);
    button->setIcon(Theme::icon(Theme::Icon(icon)));
    button->setIconSize(QSize(20, 20));
    button->setProperty("flat", true);
    button->setFocusPolicy(Qt::NoFocus);
    if (action)
    {
        const QString shortcut = action->shortcut().toString(QKeySequence::NativeText);
        button->setToolTip(shortcut.isEmpty() ? action->text() : QString("%1 (%2)").arg(action->text(), shortcut));
        button->setAccessibleName(action->text());
        connect(button, &QToolButton::clicked, action, &QAction::trigger);
    }
    return button;
}

//the song, the mode, the tracks
QWidget *Symphonium::createTopBar()
{
    title = new ElidedLabel;
    title->setObjectName("songTitle");
    QFont font = title->font();
    font.setPointSizeF(font.pointSizeF() * 1.2);
    title->setFont(font);
    composer = new ElidedLabel;
    composer->setObjectName("songComposer");
    QVBoxLayout *song = new QVBoxLayout;
    song->setSpacing(0);
    song->addStretch();
    song->addWidget(title);
    song->addWidget(composer);
    song->addStretch();

    QFrame *modeBox = new QFrame;
    modeBox->setObjectName("modes");
    QHBoxLayout *modeLayout = new QHBoxLayout(modeBox);
    modeLayout->setContentsMargins(3, 3, 3, 3);
    modeLayout->setSpacing(0);
    modes = new QButtonGroup(this);
    const QStringList names = {tr("Listen"), tr("Learn"), tr("Play", "mode: the user plays the piano"), tr("Review", "mode: see what was played, after playing")};
    const QStringList tips = {tr("Listen to the song"), tr("The song waits for you to play the right notes"), tr("Play along with the song"), tr("See what you played right, late or wrong")};
    for (int i = 0; i < names.size(); i++)
    {
        QPushButton *button = new QPushButton(names[i]);
        button->setToolTip(tips[i]);
        button->setCheckable(true);
        button->setFocusPolicy(Qt::NoFocus);
        modes->addButton(button, i);
        modeLayout->addWidget(button);
    }
    modes->button(0)->setChecked(true);
    connect(modes, &QButtonGroup::idClicked, this, &Symphonium::selectMode);

    tracks = new ComboBox;
    tracks->setObjectName("tracks");
    tracks->setToolTip(tr("Tracks to play"));
    tracks->setFocusPolicy(Qt::NoFocus);
    tracks->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    tracks->setMaximumWidth(230);
    tracks->setMinimumWidth(130);
    connect(tracks, &QComboBox::activated, this, [this](int index) { selectTrack(tracks->itemData(index).toInt()); });
    fillTracks();

    displayButton = new QPushButton(tr("Display"));
    displayButton->setObjectName("displayButton");
    displayButton->setToolTip(tr("Choose how the neck and the notes are shown"));
    displayButton->setCheckable(true);
    displayButton->setFocusPolicy(Qt::NoFocus);
    connect(displayButton, &QPushButton::clicked, this, &Symphonium::openStudio);

    settingsButton = toolButton(nullptr, Theme::Settings, "settingsButton");
    settingsButton->setToolTip(tr("Settings"));
    settingsButton->setAccessibleName(tr("Settings"));
    connect(settingsButton, &QToolButton::clicked, this, [this]() {
        settingsPanel->adjustSize();
        settingsPanel->move(settingsButton->mapToGlobal(QPoint(settingsButton->width() - settingsPanel->width(), settingsButton->height() + 6)));
        settingsPanel->show();
    });

    topBar = new QFrame;
    topBar->setObjectName("topBar");
    topBar->setFixedHeight(58);
    QHBoxLayout *layout = new QHBoxLayout(topBar);
    layout->setContentsMargins(14, 0, 14, 0);
    layout->setSpacing(12);
    layout->addWidget(toolButton(ui->actionLibrary_Panel, Theme::Library, "libraryButton"));
    layout->addLayout(song, 1);
    layout->addWidget(modeBox, 0, Qt::AlignVCenter);
    QHBoxLayout *right = new QHBoxLayout;
    right->setSpacing(8);
    right->addStretch();
    right->addWidget(tracks);
    right->addWidget(displayButton);
    right->addWidget(settingsButton);
    layout->addLayout(right, 1);
    return topBar;
}

//play, position, loop, speed, volume
QWidget *Symphonium::createPlayBar()
{
    GameOptions &options = manager.options;

    playButton = toolButton(ui->actionPlay_Pause, Theme::Play, "playButton");
    playButton->setProperty("flat", false);
    playButton->setIcon(Theme::icon(Theme::Play, Theme::window));
    playButton->setIconSize(QSize(24, 24));

    slider = new SeekBar;
    slider->setObjectName("slider");
    connect(slider, &QSlider::valueChanged, this, &Symphonium::moveTo);
    time = new QLabel;
    time->setObjectName("time");
    time->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    time->setMinimumWidth(time->fontMetrics().horizontalAdvance("00:00 / 00:00") + 2);

    loopButton = new QPushButton(tr("Loop"));
    loopButton->setObjectName("loop");
    loopButton->setCheckable(true);
    loopButton->setFocusPolicy(Qt::NoFocus);
    loopButton->setToolTip(tr("Repeat a part of the song"));
    loopBegin = new QTimeEdit;
    loopBegin->setObjectName("loopBegin");
    loopBegin->setToolTip(tr("Beginning of the loop"));
    loopEnd = new QTimeEdit;
    loopEnd->setObjectName("loopEnd");
    loopEnd->setToolTip(tr("End of the loop"));
    QWidget *loopTimes = new QWidget;
    QHBoxLayout *loopLayout = new QHBoxLayout(loopTimes);
    loopLayout->setContentsMargins(0, 0, 0, 0);
    loopLayout->setSpacing(4);
    for (QTimeEdit *edit : {loopBegin, loopEnd})
    {
        new ClickToEdit(edit);
        edit->setDisplayFormat("m:ss");
        edit->setAlignment(Qt::AlignCenter);
        edit->setFixedWidth(edit->fontMetrics().horizontalAdvance("00:00") + 22);
        connect(edit, &QTimeEdit::timeChanged, this, &Symphonium::setLoop);
        if (edit == loopEnd) loopLayout->addWidget(new QLabel(QString(QChar(0x2013))));
        loopLayout->addWidget(edit);
    }
    loopTimes->hide();
    connect(loopButton, &QPushButton::toggled, this, [this, loopTimes](bool on) {
        updateVolumeSlider(); //first, to make room
        loopTimes->setVisible(on);
    });
    connect(loopButton, &QPushButton::toggled, this, &Symphonium::setLoop);
    connect(slider, &SeekBar::loopChanged, this, [this](int begin, int end) {
        const QTime zero(0, 0, 0);
        //each time limits the other one : the one that goes away from the other first
        if (begin < zero.secsTo(loopBegin->time())) { loopBegin->setTime(zero.addSecs(begin)); loopEnd->setTime(zero.addSecs(end)); }
        else { loopEnd->setTime(zero.addSecs(end)); loopBegin->setTime(zero.addSecs(begin)); }
    });

    speed = new QSpinBox;
    speed->setObjectName("speed");
    speed->setRange(1, 500);
    speed->setSingleStep(10);
    //: %1 is a number, like in "Speed 100%"
    const QString speedText = tr("Speed %1%");
    speed->setPrefix(speedText.section("%1", 0, 0));
    speed->setSuffix(speedText.section("%1", 1));
    speed->setValue(100);
    speed->setFixedWidth(speed->fontMetrics().horizontalAdvance(speed->prefix() + "500" + speed->suffix()) + 18);
    speed->setToolTip(tr("Click to type a value, double click for 100%"));
    connect(speed, &QSpinBox::valueChanged, this, [this](int value) {
        manager.RTFactor = value / 100.;
        if (!song.isEmpty()) speeds[song] = value;
    });

    metronome = new QPushButton;
    metronome->setObjectName("metronome");
    metronome->setCheckable(true);
    metronome->setFocusPolicy(Qt::NoFocus);
    metronome->setIconSize(QSize(20, 20));
    metronome->setAccessibleName(tr("Metronome"));
    connect(metronome, &QPushButton::toggled, this, [this](bool on) {
        manager.isMetronomeOn = on;
        updateMetronome();
    });
    metronomeVolume = new QToolButton;
    metronomeVolume->setObjectName("metronomeVolume");
    metronomeVolume->setIcon(Theme::icon(Theme::Down));
    metronomeVolume->setIconSize(QSize(12, 12));
    metronomeVolume->setFocusPolicy(Qt::NoFocus);
    metronomeVolume->setToolTip(tr("Volume of the metronome"));
    metronomeVolume->setAccessibleName(metronomeVolume->toolTip());
    metronomeVolume->setPopupMode(QToolButton::InstantPopup);
    QMenu *levels = new QMenu(metronomeVolume);
    QActionGroup *onlyOne = new QActionGroup(levels);
    for (const auto &[text, percent] : {std::pair(tr("Soft", "volume"), 40), std::pair(tr("Normal", "volume"), 100), std::pair(tr("Loud", "volume"), 170)})
    {
        QAction *level = levels->addAction(text);
        level->setCheckable(true);
        level->setChecked(options.metronomeVolume == percent);
        onlyOne->addAction(level);
        connect(level, &QAction::triggered, this, [this, percent]() {
            manager.options.metronomeVolume = percent;
            manager.options.isConfigModified = true;
        });
    }
    metronomeVolume->setMenu(levels);
    updateMetronome();

    QLabel *volumeIcon = new QLabel;
    volumeIcon->setPixmap(Theme::icon(Theme::Volume).pixmap(QSize(20, 20), devicePixelRatio()));
    volumeSlider = new QSlider(Qt::Horizontal);
    volumeSlider->setObjectName("volumeSlider");
    volumeSlider->setRange(0, 200);
    volumeSlider->setPageStep(10);
    volumeSlider->setFixedWidth(84);
    volumeSlider->setFocusPolicy(Qt::NoFocus);
    volumeSlider->setToolTip(tr("Volume"));
    volumeSlider->setValue(options.volume);
    QSpinBox *volume = new QSpinBox;
    volume->setObjectName("volume");
    new ClickToEdit(volume, 100);
    volume->setRange(0, 500); //more than the slider, for the songs that are too quiet
    volume->setSuffix("%");
    volume->setValue(options.volume);
    volume->setAlignment(Qt::AlignCenter);
    volume->setFixedWidth(volume->fontMetrics().horizontalAdvance("500%") + 18);
    volume->setToolTip(tr("Volume: click to type a value, double click for 100%"));
    connect(volumeSlider, &QSlider::valueChanged, volume, &QSpinBox::setValue);
    connect(volume, &QSpinBox::valueChanged, this, [this](int value) {
        const QSignalBlocker blocker(volumeSlider); //it stops at 200
        volumeSlider->setValue(value);
        manager.options.volume = value;
        manager.options.isConfigModified = true;
        manager.userVolumeMultiplier = value / 100.; //sent by the next updates
    });

    playBar = new QFrame;
    playBar->setObjectName("playBar");
    playBar->setFixedHeight(58);
    QHBoxLayout *layout = new QHBoxLayout(playBar);
    layout->setContentsMargins(14, 0, 14, 0);
    layout->setSpacing(10);
    QHBoxLayout *transport = new QHBoxLayout;
    transport->setSpacing(4);
    transport->addWidget(toolButton(ui->actionSkip_Back, Theme::Back, "backButton"));
    transport->addWidget(playButton);
    transport->addWidget(toolButton(ui->actionStop, Theme::Stop, "stopButton"));
    transport->addWidget(toolButton(ui->actionSkip_Fwd, Theme::Forward, "forwardButton"));
    layout->addLayout(transport);
    layout->addWidget(slider, 1);
    layout->addWidget(time);
    layout->addWidget(loopButton);
    layout->addWidget(loopTimes);
    layout->addWidget(new Stepper(speed, 100));
    QHBoxLayout *metronomeLayout = new QHBoxLayout;
    metronomeLayout->setSpacing(2);
    metronomeLayout->addWidget(metronome);
    metronomeLayout->addWidget(metronomeVolume);
    layout->addLayout(metronomeLayout);
    QHBoxLayout *volumeLayout = new QHBoxLayout;
    volumeLayout->setSpacing(6);
    volumeLayout->addWidget(volumeIcon);
    volumeLayout->addWidget(volumeSlider);
    volumeLayout->addWidget(volume);
    layout->addLayout(volumeLayout);
    return playBar;
}

QWidget *Symphonium::createBottomBar()
{
    midiStatus = new QPushButton;
    midiStatus->setObjectName("midiStatus");
    midiStatus->setFocusPolicy(Qt::NoFocus);
    midiStatus->setToolTip(tr("Choose the MIDI devices"));
    connect(midiStatus, &QPushButton::clicked, this, [this]() { showPreferences(Preferences::Midi); });

    bottomBar = new QFrame;
    bottomBar->setObjectName("bottomBar");
    QHBoxLayout *layout = new QHBoxLayout(bottomBar);
    layout->setContentsMargins(8, 2, 8, 2);
    layout->addWidget(midiStatus);
    layout->addStretch();
    return bottomBar;
}

//the settings that are not often changed
QFrame *Symphonium::createSettingsPanel()
{
    GameOptions &options = manager.options;
    QFrame *panel = new QFrame(this, Qt::Popup);
    panel->setObjectName("settingsPanel");
    QGridLayout *grid = new QGridLayout(panel);
    grid->setContentsMargins(18, 16, 18, 16);
    grid->setHorizontalSpacing(28);
    grid->setVerticalSpacing(14);

    auto addRow = [&](const QString &name, const QString &help, QWidget *widget) {
        QLabel *label = new QLabel(name), *soft = new QLabel(help);
        soft->setProperty("soft", true);
        QVBoxLayout *texts = new QVBoxLayout;
        texts->setSpacing(1);
        texts->addWidget(label);
        texts->addWidget(soft);
        const int row = grid->rowCount();
        grid->addLayout(texts, row, 0);
        grid->addWidget(widget, row, 1, Qt::AlignRight | Qt::AlignVCenter);
    };

    QCheckBox *songFrets = new QCheckBox;
    songFrets->setObjectName("onlySongFrets");
    songFrets->setAccessibleName(tr("Only the frets of the song"));
    songFrets->setChecked(options.onlySongFrets);
    songFrets->setEnabled(Instrument::find(options.instrument).hasStrings());
    connect(songFrets, &QCheckBox::toggled, this, [this](bool checked) {
        manager.options.onlySongFrets = checked;
        manager.options.isConfigModified = true;
    });

    QComboBox *instrument = new ComboBox;
    instrument->setObjectName("instrument");
    for (const Instrument &each : Instrument::all()) instrument->addItem(each.name(), each.id);
    instrument->setCurrentIndex(instrument->findData(Instrument::find(options.instrument).id));
    connect(instrument, &QComboBox::activated, this, [this, instrument, songFrets]() {
        manager.silence(); //the channels may change
        manager.options.instrument = instrument->currentData().toString();
        if (preferences) preferences->updateSeparateChannels();
        manager.options.isConfigModified = true;
        songFrets->setEnabled(Instrument::find(manager.options.instrument).hasStrings());
        chooseTrack();
        updateSidePanel();
    });

    QDoubleSpinBox *visibleTime = new QDoubleSpinBox;
    visibleTime->setObjectName("visibleTime");
    visibleTime->setRange(1, 20);
    //: seconds, after a number
    const QString seconds = tr(" s");
    visibleTime->setSuffix(seconds);
    visibleTime->setDecimals(1);
    visibleTime->setValue(options.visibleTime);
    connect(visibleTime, &QDoubleSpinBox::valueChanged, this, [this](double value) {
        manager.options.visibleTime = value;
        manager.options.isConfigModified = true;
        studio->refresh();
    });

    QDoubleSpinBox *restartPause = new QDoubleSpinBox;
    restartPause->setObjectName("restartPause");
    restartPause->setRange(0, 60);
    restartPause->setSingleStep(0.5);
    restartPause->setSuffix(seconds);
    restartPause->setDecimals(1);
    restartPause->setValue(options.timeB4Restart);
    connect(restartPause, &QDoubleSpinBox::valueChanged, this, [this](double value) {
        manager.options.timeB4Restart = value;
        manager.options.isConfigModified = true;
    });

    QSpinBox *transpose = new QSpinBox;
    transpose->setObjectName("transpose");
    transpose->setRange(-50, 50);
    transpose->setValue(options.transpose);
    connect(transpose, &QSpinBox::valueChanged, this, [this](int value) {
        manager.silence(); //the note offs will be transposed differently
        manager.transpose = value;
        manager.options.transpose = value;
        manager.options.isConfigModified = true;
    });

    QCheckBox *forward = new QCheckBox;
    forward->setObjectName("forwardKeyboard");
    forward->setAccessibleName(tr("Replay my keyboard through the output"));
    forward->setChecked(options.forwardKeyboard);
    connect(forward, &QCheckBox::toggled, this, [this](bool checked) {
        manager.restreamMIDIIn = checked;
        manager.options.forwardKeyboard = checked;
        manager.options.isConfigModified = true;
    });

    for (QAbstractSpinBox *spin : QList<QAbstractSpinBox *>{visibleTime, restartPause, transpose})
        spin->setFixedWidth(spin->fontMetrics().horizontalAdvance("60.0" + seconds) + 22);
    addRow(tr("Instrument"), tr("How the notes are shown"), instrument);
    addRow(tr("Only the frets of the song"), tr("Otherwise, %1 frets").arg(Instrument::maxFret), songFrets);
    addRow(tr("Visible time"), tr("How far ahead the notes are shown"), new Stepper(visibleTime, 5.));
    addRow(tr("Pause between repeats"), tr("Half before the song, half after"), new Stepper(restartPause, 5.));
    addRow(tr("Transpose"), tr("In semitones"), new Stepper(transpose, 0));
    addRow(tr("Replay my keyboard through the output"), tr("Leave it off if your piano makes its own sound"), forward);
    return panel;
}

//shown above the piano when no song is selected
void Symphonium::createWelcome()
{
    welcome = new QWidget;
    welcomeText = new QLabel;
    welcomeText->setObjectName("welcomeText");
    welcomeText->setAlignment(Qt::AlignCenter);
    QFont font = welcomeText->font();
    font.setPointSizeF(font.pointSizeF() * 1.5);
    welcomeText->setFont(font);
    welcomeButton = new QPushButton(tr("Add files..."));
    welcomeButton->setFocusPolicy(Qt::NoFocus);
    connect(welcomeButton, &QPushButton::clicked, ui->actionAdd_File_To_Lib, &QAction::trigger);
    QVBoxLayout *box = new QVBoxLayout(welcome);
    box->setSpacing(16);
    box->addWidget(welcomeText);
    box->addWidget(welcomeButton, 0, Qt::AlignCenter);

    QVBoxLayout *layout = new QVBoxLayout(displayArea);
    layout->addStretch(3);
    layout->addWidget(welcome, 0, Qt::AlignCenter);
    layout->addStretch(5); //the piano is below
}

//when the window is narrow, the times of the loop take its place. The volume can still be typed.
void Symphonium::updateVolumeSlider()
{
    volumeSlider->setVisible(!loopButton->isChecked() || width() >= 1120);
}

void Symphonium::resizeEvent(QResizeEvent *event)
{
    updateVolumeSlider();
    QMainWindow::resizeEvent(event);
}

// ---- Update ----

//update manager and display periodically
void Symphonium::update()
{
    manager.update(); //250Hz
    checkSound();
    displayArea->getParamsFromManager(&manager);
    if (studio->isVisible() && !manager.isMIDIPlaying) studio->showDemo(*displayArea);
    if (manager.gameMode == GameManager::REVIEW) reviewPanel->followSong();
    displayArea->update(); //60hz output seems jumpy; 250hz output seems nice, so lets let it that way

    const bool isValid = manager.isMidiSelectedFileValid;
    {
        const double ratio = isValid && manager.songDuration > 0 ? manager.songTime/manager.songDuration : 0;
        const QSignalBlocker blocker(slider); //only the user moves the song through the slider
        slider->setValue(qRound(ratio*1000));
    }
    time->setText(isValid ? QString("%1 / %2").arg(timeText(manager.songTime), timeText(manager.songDuration)) : QString());

    if (isPlayShown != manager.isMIDIPlaying)
    {
        isPlayShown = manager.isMIDIPlaying;
        ui->actionPlay_Pause->setText(isPlayShown ? tr("Pause") : tr("Play"));
        playButton->setIcon(Theme::icon(isPlayShown ? Theme::Pause : Theme::Play, Theme::window));
        playButton->setToolTip(QString("%1 (%2)").arg(ui->actionPlay_Pause->text(), ui->actionPlay_Pause->shortcut().toString(QKeySequence::NativeText)));
        playButton->setAccessibleName(ui->actionPlay_Pause->text());
    }
    if (manager.options.isConfigModified && !saveTimer->isActive() && !saveFailed) saveTimer->start();
}

static QString noAudioText() { return Symphonium::tr("No audio output was found, or it was lost. The sound will start again by itself as soon as there is one."); }
static QString noBankText() { return Symphonium::tr("The sounds of the instruments are missing."); }
static QString noKeyboardText() { return Symphonium::tr("You need a MIDI keyboard to learn or play a song."); }

//the built-in sound is opened and watched by its own thread
void Symphonium::checkSound()
{
    const SynthOutput::State state = manager.synth.state();
    if (state == soundState) return;
    soundState = state;
    messages->remove(noAudioText());
    messages->remove(noBankText());
    if (state == SynthOutput::NoDevice) messages->add(noAudioText(), QString(), {}, true);
    if (state == SynthOutput::NoBank)
        messages->add(noBankText(), tr("Built-in sound..."), [this]() { showPreferences(Preferences::Sound); }, true);
}

void Symphonium::save()
{
    if (!manager.options.saveConfig())
    {
        saveFailed = true; //do not try again every second
        messages->add(tr("Unable to save your settings in %1").arg(manager.options.settingsFileName), QString(), {}, true);
        return;
    }
    manager.options.isConfigModified = false;
}

void Symphonium::closeEvent(QCloseEvent *event)
{
    if (!isFullScreen()) manager.options.windowGeometry = saveGeometry();
    manager.options.saveConfig();
    event->accept();
}

void Symphonium::showMessage(const QString &text, const QString &actionText, std::function<void()> action)
{
    messages->add(text, actionText, action);
}

// ---- Library and song ----

void Symphonium::on_actionAdd_File_To_Lib_triggered() { library->chooseFiles(); }
void Symphonium::on_actionAdd_Folder_To_Lib_triggered() { library->chooseFolder(); }

void Symphonium::selectSong(const QString &path)
{
    manager.silence();
    const bool wasPlaying = manager.isMIDIPlaying;
    manager.isMIDIPlaying = false;
    manager.isMidiSelectedFileValid = false;
    if (!path.isEmpty()) manager.selectMIDIFile(path);
    updateWelcome();

    const bool isValid = manager.isMidiSelectedFileValid;
    song = isValid ? path : QString();
    speed->setValue(speeds.value(song, 100));
    title->setText(isValid ? LibraryPanel::songTitle(path) : QString());
    composer->setText(isValid ? LibraryPanel::songComposer(path) : QString());
    composer->setVisible(!composer->text().isEmpty());
    slider->setSong(isValid ? manager.songDuration : 0, &manager.measures);
    updateMetronome();
    chooseTrack();
    forgetReviewMessages();
    if (manager.gameMode == GameManager::REVIEW)
    {
        showMode();
        manager.reviewPreviousSession();
    }
    if (!isValid) return;
    manager.isMIDIPlaying = wasPlaying;

    //by default the loop is the whole song, rounded up to the next second
    const QTime zero(0,0,0);
    const QTime songEnd = zero.addSecs(std::max(1, (int)std::ceil(manager.songDuration)));
    loopBegin->setMinimumTime(zero);
    loopBegin->setTime(zero);
    loopEnd->setMinimumTime(zero.addSecs(1));
    loopEnd->setMaximumTime(songEnd);
    loopEnd->setTime(songEnd);
    loopBegin->setMaximumTime(songEnd.addSecs(-1));
    setLoop();
}

//it stays on for the next song that has measures
void Symphonium::updateMetronome()
{
    const bool isKnown = manager.isMidiSelectedFileValid && !manager.beats.empty();
    metronome->setEnabled(isKnown);
    metronomeVolume->setEnabled(isKnown);
    metronome->setIcon(Theme::icon(Theme::Metronome, metronome->isChecked() ? Theme::window : QColor(0xD9, 0xD6, 0xCD)));
    metronome->setToolTip(isKnown || !manager.isMidiSelectedFileValid ? tr("Metronome") : tr("Metronome: this song does not tell where its measures are"));
}

void Symphonium::updateWelcome()
{
    welcome->setVisible(!manager.isMidiSelectedFileValid && !displayButton->isChecked()); //the studio shows an example
    welcomeText->setText(library->isEmpty() ? tr("Add songs to start") : tr("Choose a song in the library"));
    QPalette palette = welcomeText->palette(); //readable on the background chosen by the user
    palette.setColor(QPalette::WindowText, manager.options.backgroundColor.lightness() > 128 ? Theme::window : Theme::ivory);
    welcomeText->setPalette(palette);
}

void Symphonium::fillTracks()
{
    const int selected = manager.selectedTrack;
    tracks->clear();
    tracks->addItem(tr("All tracks"), 0);
    if (manager.isMidiSelectedFileValid)
    {
        const QVector<QColor> &colors = manager.options.MIDINoteColors;
        for (int i = 0; i < manager.midifile.getTrackCount(); i++)
        {
            if (!manager.trackHasNotes(i)) continue; //title, copyright, pedal ...
            const QString name = manager.trackName(i);
            const QColor color = colors.at(std::min(i, int(colors.size()) - 1));
            tracks->addItem(Theme::colorIcon(color), name.isEmpty() ? tr("Track %1").arg(i) : QString("%1: %2").arg(i).arg(name), i + 1);
        }
    }
    tracks->setCurrentIndex(std::max(0, tracks->findData(selected)));
    tracks->setEnabled(tracks->count() > 1);
}

void Symphonium::chooseTrack()
{
    const Instrument &instrument = Instrument::find(manager.options.instrument);
    const bool isSearched = manager.isMidiSelectedFileValid && instrument.hasStrings();
    selectTrack(isSearched ? findTrack(manager.midifile, instrument.firstProgram, instrument.lastProgram) + 1 : 0); //0 : all of them
    fillTracks();
}

void Symphonium::selectTrack(int track)
{
    manager.silence();
    manager.selectedTrack = track;
}

void Symphonium::selectMode(int mode)
{
    if ((mode == 1 || mode == 2) && !manager.hasKeyboard()) // don't change the gamemode if there isnt any MIDI keyboard
    {
        showMessage(noKeyboardText(), tr("MIDI devices..."), [this]() { showPreferences(Preferences::Midi); });
        modes->button(manager.gameMode)->setChecked(true);
        return;
    }
    if (mode == GameManager::REVIEW)
    {
        manager.startReview();
        manager.reviewPreviousSession(); //if nothing was played yet
    }
    else
    {
        manager.silence();
        manager.gameMode = mode;
        manager.showReview();
    }
    modes->button(mode)->setChecked(true);
    showMode();
}

void Symphonium::showMode()
{
    const bool isReview = manager.gameMode == GameManager::REVIEW;
    if (isReview) forgetReviewMessages();
    reviewPanel->setOn(isReview);
    reviewPanel->refresh();
    ui->actionLibrary_Panel->setEnabled(!reviewPanel->hasReview());
    findChild<QToolButton *>("libraryButton")->setEnabled(!reviewPanel->hasReview());
    updateSidePanel();
}

void Symphonium::openStudio(bool on)
{
    displayButton->setChecked(on);
    updateSidePanel();
}

void Symphonium::updateSidePanel()
{
    const bool hasStudio = Instrument::find(manager.options.instrument).hasStrings() && manager.gameMode != GameManager::REVIEW;
    if (!hasStudio) displayButton->setChecked(false);
    displayButton->setVisible(hasStudio);
    const bool isStudio = displayButton->isChecked();
    studio->setVisible(isStudio && !isFullScreen());
    library->setVisible(!isStudio && manager.options.showLibrary && !isFullScreen() && !reviewPanel->hasReview()); //the summary of the review takes its place
    updateWelcome();
}

// ---- Review ----

static QString comparedText() { return Symphonium::tr("What you played was compared with the song."); }
static QString repeatedText() { return Symphonium::tr("This passage is repeated at %1% of the speed.").arg(70); }

void Symphonium::forgetReviewMessages()
{
    messages->remove(comparedText());
    messages->remove(repeatedText());
}

void Symphonium::takeReviewed()
{
    if (manager.gameMode == GameManager::REVIEW) showMode();
    else if (manager.gameMode == 2 && manager.reviewed->reason == TakeEnd::SongEnd) selectMode(GameManager::REVIEW);
    else showMessage(comparedText(), tr("See the review"), [this]() { selectMode(GameManager::REVIEW); });
}

//play a passage again and again, more slowly
void Symphonium::replay(double begin, double end)
{
    const std::shared_ptr<const ReviewedTake> reviewed = manager.reviewed;
    const int previousSpeed = speed->value();
    selectMode(2);
    if (manager.gameMode != 2) return; //there is no MIDI device
    const QTime zero(0, 0, 0);
    loopButton->setChecked(false); //the bounds can be changed in any order
    loopBegin->setMaximumTime(loopEnd->maximumTime().addSecs(-1));
    loopBegin->setTime(zero.addSecs(int(std::floor(std::max(0., begin)))));
    loopEnd->setTime(zero.addSecs(int(std::ceil(end))));
    loopButton->setChecked(true);
    speed->setValue(70);
    manager.seek(manager.intInitTime - manager.options.timeB4Restart/2.0);
    manager.isMIDIPlaying = true;
    messages->remove(repeatedText());
    messages->add(repeatedText(), tr("Back to the review"), [this, reviewed, previousSpeed]() {
        loopButton->setChecked(false);
        speed->setValue(previousSpeed);
        selectMode(GameManager::REVIEW);
        manager.showTake(reviewed); //not the last repeat
        showMode();
    }, true);
}

void Symphonium::keyPressEvent(QKeyEvent *event) //only if the widget that has the focus does not use this key
{
    const bool isUp = event->key() == Qt::Key_Up;
    if (manager.gameMode == GameManager::REVIEW && (isUp || event->key() == Qt::Key_Down)) reviewPanel->step(isUp ? 1 : -1);
    else QMainWindow::keyPressEvent(event);
}

// ---- Playback ----

void Symphonium::on_actionPlay_Pause_triggered()
{
    if (!manager.isMidiSelectedFileValid)
    {
        showMessage(library->isEmpty() ? tr("Add songs to the library first.") : tr("Choose a song in the library first."));
        return;
    }
    manager.isMIDIPlaying = !manager.isMIDIPlaying;
    if (!manager.isMIDIPlaying) manager.silence();
}

void Symphonium::on_actionStop_triggered()
{
    manager.isMIDIPlaying = false;
    manager.seek((manager.isIntervalOn ? manager.intInitTime : 0) - manager.options.timeB4Restart/2.0);

    // Send a all notes off midi signal.
    manager.sendStopMessage();
}

void Symphonium::on_actionSkip_Fwd_triggered()
{
    if (!manager.isMidiSelectedFileValid) return;
    if (manager.gameMode == GameManager::REVIEW) { reviewPanel->step(0.2); return; }
    manager.seek(manager.songTime + manager.songDuration/10.0);
}

void Symphonium::on_actionSkip_Back_triggered()
{
    if (!manager.isMidiSelectedFileValid) return;
    if (manager.gameMode == GameManager::REVIEW) { reviewPanel->step(-0.2); return; }
    manager.seek(std::max(manager.songTime - manager.songDuration/10.0, -manager.options.timeB4Restart/2.0));
}

void Symphonium::moveTo(int position)
{
    if (!manager.isMidiSelectedFileValid) return;
    manager.seek(position == 0 ? -manager.options.timeB4Restart/2.0 : position/1000.0*manager.songDuration);
}

void Symphonium::setLoop()
{
    const QTime zero(0,0,0);
    const int begin = zero.secsTo(loopBegin->time()), end = zero.secsTo(loopEnd->time());
    if (manager.isMidiSelectedFileValid)
    {
        loopEnd->setMinimumTime(zero.addSecs(begin + 1));
        loopBegin->setMaximumTime(zero.addSecs(end - 1));
    }
    manager.intInitTime = begin;
    manager.intFinalTime = end;
    manager.isIntervalOn = loopButton->isChecked();
    slider->setLoop(manager.isIntervalOn, begin, end);
}

// ---- MIDI devices ----

void Symphonium::connectDevices()
{
    manager.startEngine();
    if (!manager.createRTMIDIobjects())
    { //cannot create RTmidi objects, software issue that a user cannot solve
        QMessageBox Msgbox;
        Msgbox.setWindowTitle(tr("Technical error"));
        Msgbox.setTextFormat(Qt::RichText);
        Msgbox.setText("<center>" + tr("Software error while accessing the MIDI devices. My apologies.") + "<br>"
                       + tr("You can listen to the songs, but not play them.") + "<br>"
                       + tr("Feel free to contact me by opening a <a href=\"%1\">GitHub issue</a>.").arg("https://github.com/ttdm/symphonium/issues") + "</center>");
        Msgbox.exec();
        manager.connectRTMIDIToDefault(); // the built-in sound
    }
    else if (!manager.connectRTMIDIatStart())
    {
        QStringList saved;
        for (const QString &name : {manager.options.MIDIinPortName, manager.options.MIDIoutPortName})
            if (!name.isEmpty() && name != GameManager::SYNTH_NAME && !saved.contains(GameManager::portNameWithoutNumber(name))) saved << GameManager::portNameWithoutNumber(name);
        manager.connectRTMIDIToDefault();
        if (!saved.isEmpty() && manager.isMIDIDeviceReady)
            manager.notify(tr("Your MIDI device was not found (%1). Using the default one.").arg(saved.join(", ")));
    }
    updateMidiStatus();
}

void Symphonium::updateMidiStatus()
{
    const QString in = GameManager::portNameWithoutNumber(manager.midiInName), out = manager.isSynthUsed() ? tr("Built-in sound") : GameManager::portNameWithoutNumber(manager.midiOutName);
    const QString arrow = QString(" %1 ").arg(QChar(0x2192));
    if (in.isEmpty() && out.isEmpty()) midiStatus->setText(tr("MIDI: no device"));
    else midiStatus->setText(tr("MIDI: %1").arg((in.isEmpty() ? tr("no keyboard") : in) + arrow + (out.isEmpty() ? tr("no sound") : out)));
    midiStatus->setIcon(Theme::colorIcon(in.isEmpty() && out.isEmpty() ? noDevice : in.isEmpty() || out.isEmpty() ? someDevices : allDevices));
}

// ---- Menus ----

void Symphonium::showPreferences(int section)
{
    if (!preferences)
    {
        preferences = new Preferences(manager, {ui->actionShow_Measures, ui->actionShow_Octaves}, this);
        connect(preferences, &Preferences::devicesChanged, this, [this]() {
            if (manager.hasKeyboard()) messages->remove(noKeyboardText());
            if (!manager.hasKeyboard() && (manager.gameMode == 1 || manager.gameMode == 2)) selectMode(0);
            updateMidiStatus();
        });
        connect(preferences, &Preferences::colorsChanged, this, [this]() { fillTracks(); updateWelcome(); });
    }
    preferences->showSection(Preferences::Section(section));
}

void Symphonium::on_actionselect_MIDI_device_triggered() { showPreferences(Preferences::Midi); }
void Symphonium::on_actionPreferences_triggered() { showPreferences(Preferences::Midi); }
void Symphonium::on_actionColors_triggered() { showPreferences(Preferences::Colors); }

void Symphonium::on_actionLibrary_Panel_toggled(bool checked)
{
    if (manager.options.showLibrary == checked) return;
    if (displayButton->isChecked()) //the library was hidden by the studio: show it again
    {
        openStudio(false);
        if (!checked) { ui->actionLibrary_Panel->setChecked(true); return; }
    }
    manager.options.showLibrary = checked;
    manager.options.isConfigModified = true;
    updateSidePanel();
}

void Symphonium::on_actionShow_Measures_toggled(bool checked)
{
    if (manager.options.showMeasures == checked) return;
    manager.options.showMeasures = checked;
    manager.options.isConfigModified = true;
}

void Symphonium::on_actionShow_Octaves_toggled(bool checked)
{
    if (manager.options.showOctaves == checked) return;
    manager.options.showOctaves = checked;
    manager.options.isConfigModified = true;
}

void Symphonium::on_actionFull_Screen_triggered(bool checked)
{
    if (checked && !isFullScreen()) manager.options.windowGeometry = saveGeometry();
    setWindowState(windowState().setFlag(Qt::WindowFullScreen, checked));
}

//in full screen, only the notes, the piano and the playback bar stay
void Symphonium::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() != QEvent::WindowStateChange || !splitter) return;
    const bool full = isFullScreen();
    ui->actionFull_Screen->setChecked(full);
    ui->menubar->setVisible(!full);
    topBar->setVisible(!full);
    bottomBar->setVisible(!full);
    updateSidePanel();
}

void Symphonium::on_actionAbout_triggered()
{
    QMessageBox Msgbox;
    Msgbox.setWindowTitle(tr("About Symphonium"));
    Msgbox.setTextFormat(Qt::RichText);
    Msgbox.setText("<center><b>Symphonium " + QCoreApplication::applicationVersion() + "</b><br><br>"
                   + tr("Symphonium is an open source and cross-platform project designed to help you learn to play the piano.") + "<br>"
                   + tr("More information can be found on its <a href=\"%1\">website</a>.").arg("https://symphonium.net") + "<br>"
                   + tr("Its source code is on <a href=\"%1\">GitHub</a>. Any help to improve it is welcome!").arg("https://github.com/ttdm/symphonium/") + "<br>"
                   + tr("It uses %1.").arg("Qt, RtMidi, MidiFile, <a href=\"https://www.fluidsynth.org\">FluidSynth</a> (LGPL 2.1), GCE-Math, stb_vorbis, miniaudio, LZMA SDK, bzip2, GeneralUser GS (S. Christian Collins)") + "<br>"
                   + tr("Initially developed by %1.").arg("<a href=\"https://ttdm.github.io/\">TTDM</a>") + "</center>");
    Msgbox.exec();
}

void Symphonium::on_actionOnline_FAQ_triggered()
{
    QDesktopServices::openUrl(QUrl("https://symphonium.net/faq/"));
}
