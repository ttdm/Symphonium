#include "preferences.h"
#include "gamemanager.h"
#include "language.h"
#include "soundbanks.h"
#include "widgets.h"

#include <QAction>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

static QLabel *softLabel(const QString &text)
{
    QLabel *label = new QLabel(text);
    label->setProperty("soft", true);
    label->setWordWrap(true);
    return label;
}

static void addRow(QWidget *section, const QString &name, QWidget *widget)
{
    QHBoxLayout *row = new QHBoxLayout;
    row->addWidget(new QLabel(name), 1);
    row->addWidget(widget);
    static_cast<QVBoxLayout *>(section->layout())->addLayout(row);
}

Preferences::Preferences(GameManager &manager, const QList<QAction *> &displayActions, QWidget *parent)
    : QDialog(parent), manager(manager)
{
    setWindowTitle(tr("Preferences"));
    resize(520, 620);

    QWidget *page = new QWidget;
    content = new QVBoxLayout(page);
    content->setContentsMargins(24, 20, 24, 24);
    content->setSpacing(28);
    scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(page);
    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(scroll);

    // ---- MIDI devices ----
    QWidget *midi = addSection(tr("MIDI devices"));
    inputs = new ComboBox;
    inputs->setObjectName("midiInput");
    outputs = new ComboBox;
    outputs->setObjectName("midiOutput");
    for (QComboBox *combo : {inputs, outputs})
    {
        combo->setFixedWidth(270);
        connect(combo, &QComboBox::activated, this, &Preferences::connectDevices);
    }
    addRow(midi, tr("Keyboard (input)"), inputs);
    addRow(midi, tr("Sound (output)"), outputs);
    midi->layout()->addWidget(softLabel(tr("Use the built-in sound if your keyboard has no speakers, or if you only want to listen to the songs.")));
    forwardKeyboard = new QCheckBox(tr("Hear my keyboard through this output"));
    forwardKeyboard->setObjectName("forwardKeyboard");
    forwardKeyboard->setChecked(manager.options.forwardKeyboard);
    midi->layout()->addWidget(forwardKeyboard);
    midi->layout()->addWidget(softLabel(tr("Leave it off if your piano makes its own sound: you would hear each note twice.")));
    keyboardVolume = new QSlider(Qt::Horizontal);
    keyboardVolume->setObjectName("keyboardVolume");
    keyboardVolume->setAccessibleName(tr("Volume of my keyboard"));
    keyboardVolume->setRange(0, 200);
    keyboardVolume->setPageStep(10);
    keyboardVolume->setValue(manager.options.keyboardVolume);
    keyboardVolume->setEnabled(manager.options.forwardKeyboard);
    QLabel *percent = new QLabel(QString("%1%").arg(manager.options.keyboardVolume));
    percent->setFixedWidth(percent->fontMetrics().horizontalAdvance("200%") + 4);
    percent->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    QWidget *volume = new QWidget;
    volume->setFixedWidth(270);
    QHBoxLayout *volumeLayout = new QHBoxLayout(volume);
    volumeLayout->setContentsMargins(0, 0, 0, 0);
    volumeLayout->addWidget(keyboardVolume, 1);
    volumeLayout->addWidget(percent);
    addRow(midi, tr("Volume of my keyboard"), volume);
    connect(forwardKeyboard, &QCheckBox::toggled, this, [this](bool checked) {
        keyboardVolume->setEnabled(checked);
        this->manager.restreamMIDIIn = checked;
        this->manager.options.forwardKeyboard = checked;
        this->manager.options.isConfigModified = true;
    });
    connect(keyboardVolume, &QSlider::valueChanged, this, [this, percent](int value) {
        percent->setText(QString("%1%").arg(value));
        this->manager.options.keyboardVolume = value;
        this->manager.options.isConfigModified = true;
    });
    separateChannels = new QCheckBox(tr("Play each instrument with its own sound"));
    separateChannels->setObjectName("separateChannels");
    updateSeparateChannels();
    connect(separateChannels, &QCheckBox::toggled, this, [this](bool checked) {
        this->manager.silence(); //on the previous channels
        this->manager.options.separateChannelsChoice = checked;
        this->manager.options.isConfigModified = true;
    });
    midi->layout()->addWidget(separateChannels);
    midi->layout()->addWidget(softLabel(tr("Leave it off if some notes become silent: some digital pianos only play the first MIDI channel.")));

    // ---- Built-in sound ----
    QWidget *sound = addSection(tr("Built-in sound"));
    addBanks(sound);
    addChoice(sound, tr("Delay of the notes"), "soundBuffer", {{tr("Quick response"), 64}, {tr("Balanced"), 128}, {tr("Safe"), 512}}, manager.options.soundBuffer);
    sound->layout()->addWidget(softLabel(tr("Choose \"Safe\" if the sound crackles.")));
    addChoice(sound, tr("Reverberation"), "reverb", {{tr("Off"), 0}, {tr("Light"), 30}, {tr("Strong"), 80}}, manager.options.reverb);

    // ---- Display ----
    QWidget *display = addSection(tr("Display"));
    for (QAction *action : displayActions)
    {
        QCheckBox *box = new QCheckBox(action->text());
        box->setChecked(action->isChecked());
        connect(box, &QCheckBox::toggled, action, [action](bool checked) { if (action->isChecked() != checked) action->trigger(); });
        connect(action, &QAction::toggled, box, &QCheckBox::setChecked);
        display->layout()->addWidget(box);
    }

    GameOptions &options = manager.options;
    QComboBox *language = new ComboBox;
    language->setObjectName("language");
    language->setFixedWidth(270);
    language->addItem(tr("Same as your computer"), QString());
    for (const Language::Info &info : Language::all()) language->addItem(info.name, info.code);
    language->setCurrentIndex(std::max(0, language->findData(options.language)));
    addRow(display, tr("Language"), language);
    QLabel *restart = softLabel(tr("The language will change the next time you start Symphonium."));
    restart->hide();
    display->layout()->addWidget(restart);
    connect(language, &QComboBox::activated, this, [&options, language, restart]() {
        options.language = language->currentData().toString();
        options.isConfigModified = true;
        restart->show();
    });

    // ---- Colors ----
    QWidget *colors = addSection(tr("Colors"));
    addColor(colors, tr("Background"), [&options]() -> QColor & { return options.backgroundColor; });
    addColor(colors, tr("Keys I press"), [&options]() -> QColor & { return options.keyboardNoteColor; });
    QCheckBox *useTrackColor = new QCheckBox(tr("Use the color of the track for the keys I press"));
    useTrackColor->setObjectName("useTrackColor");
    useTrackColor->setChecked(options.useTrackColorForKeys);
    connect(useTrackColor, &QCheckBox::toggled, this, [&options](bool checked) {
        options.useTrackColorForKeys = checked;
        options.isConfigModified = true;
    });
    colors->layout()->addWidget(useTrackColor);
    for (int i = 0; i < options.MIDINoteColors.size(); i++)
        addColor(colors, i < options.MIDINoteColors.size() - 1 ? tr("Track %1").arg(i) : tr("Track %1 and more").arg(i),
                 [&options, i]() -> QColor & { return options.MIDINoteColors[i]; });
    QPushButton *reset = new QPushButton(tr("Reset the colors"));
    reset->setObjectName("resetColors");
    connect(reset, &QPushButton::clicked, this, [this]() {
        if (colorDialog) colorDialog->close();
        this->manager.options.resetColors();
        this->manager.options.isConfigModified = true;
        updateSwatches();
        emit colorsChanged();
    });
    static_cast<QVBoxLayout *>(colors->layout())->addWidget(reset, 0, Qt::AlignLeft);
    updateSwatches();
    content->addStretch(1);
}

QWidget *Preferences::addSection(const QString &title)
{
    QWidget *section = new QWidget;
    QVBoxLayout *layout = new QVBoxLayout(section);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);
    QLabel *label = new QLabel(title);
    QFont font = label->font();
    font.setPointSizeF(font.pointSizeF() * 1.3);
    label->setFont(font);
    label->setProperty("section", true);
    layout->addWidget(label);
    content->addWidget(section);
    sections << section;
    return section;
}

// One of the options of the built-in sound
QComboBox *Preferences::addChoice(QWidget *section, const QString &name, const char *id, const QList<std::pair<QString, int>> &choices, int &option)
{
    QComboBox *combo = new ComboBox;
    combo->setObjectName(id);
    combo->setFixedWidth(270);
    for (const auto &[text, value] : choices) combo->addItem(text, value);
    combo->setCurrentIndex(combo->findData(option)); // empty if it was chosen in the settings file
    addRow(section, name, combo);
    connect(combo, &QComboBox::activated, this, [this, combo, &option]() {
        option = combo->currentData().toInt();
        manager.options.isConfigModified = true;
        manager.openSynth();
    });
    return combo;
}

// ---- Sound banks ----

static const QString FROM_A_FILE = "file";

void Preferences::addBanks(QWidget *section)
{
    bankChoice = new ComboBox;
    bankChoice->setObjectName("soundBank");
    bankChoice->setFixedWidth(270);
    addRow(section, tr("Instruments"), bankChoice);
    connect(bankChoice, &QComboBox::activated, this, [this]() {
        const QString choice = bankChoice->currentData().toString();
        if (choice == FROM_A_FILE) chooseBankFile();
        else chooseBank(choice);
    });
    section->layout()->addWidget(softLabel(tr("If a bank only has a piano, the other instruments are played by GeneralUser GS.")));

    const auto size = [](qint64 bytes) { return QLocale().formattedDataSize(bytes, bytes < (1 << 30) ? 0 : 1, QLocale::DataSizeTraditionalFormat); };
    for (const SoundBank &bank : SoundBanks::downloadable())
    {
        QPushButton *button = new QPushButton;
        button->setObjectName("bank " + bank.id);
        button->setAccessibleName(bank.name);
        connect(button, &QPushButton::clicked, this, [this, id = bank.id]() { downloadOrDelete(id); });
        bankButtons << std::pair(bank.id, button);
        addRow(section, bank.name, button);
        section->layout()->addWidget(softLabel(tr("%1 to download, %2 on the disk. %3").arg(size(bank.downloadSize), size(bank.size), bank.credits)));
    }
    bankMessage = new QLabel;
    bankMessage->setObjectName("bankMessage");
    bankMessage->setWordWrap(true);
    bankMessage->hide();
    section->layout()->addWidget(bankMessage);

    download = new SoundBankDownload(this);
    connect(download, &SoundBankDownload::progress, this, [this](int percent) {
        for (const auto &[id, button] : bankButtons) if (id == download->id()) button->setText(tr("Cancel (%1%)").arg(percent));
    });
    connect(download, &SoundBankDownload::finished, this, [this](const QString &error) {
        bankMessage->setText(error);
        bankMessage->setVisible(!error.isEmpty());
        fillBanks();
    });
    fillBanks();
}

void Preferences::fillBanks()
{
    const QString current = manager.options.soundBank;
    bankChoice->clear();
    bankChoice->addItem("GeneralUser GS", QString());
    for (const SoundBank &bank : SoundBanks::downloadable()) if (!SoundBanks::path(bank.id).isEmpty()) bankChoice->addItem(bank.name, bank.id);
    if (QFileInfo(current).isAbsolute() && !SoundBanks::path(current).isEmpty()) bankChoice->addItem(QFileInfo(current).fileName(), current);
    bankChoice->addItem(tr("Choose a file..."), FROM_A_FILE);
    bankChoice->setCurrentIndex(std::max(0, bankChoice->findData(current)));

    for (const auto &[id, button] : bankButtons)
    {
        const bool isDownloading = download->id() == id;
        button->setEnabled(isDownloading || !download->isRunning());
        if (isDownloading) button->setText(tr("Cancel (%1%)").arg(0));
        else button->setText(SoundBanks::path(id).isEmpty() ? tr("Download") : tr("Delete"));
    }
}

void Preferences::chooseBank(const QString &choice)
{
    bankMessage->hide();
    manager.options.soundBank = choice;
    manager.options.isConfigModified = true;
    manager.openSynth();
    fillBanks();
}

void Preferences::chooseBankFile()
{
    fillBanks(); //if nothing is chosen
    QFileDialog *dialog = new QFileDialog(this, tr("Choose a sound bank"), QString(), tr("Sound banks (%1)").arg("*.sf2 *.sf3"));
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setFileMode(QFileDialog::ExistingFile);
    connect(dialog, &QFileDialog::fileSelected, this, [this](const QString &file) {
        if (SoundBanks::isBank(file))
        {
            chooseBank(file);
            return;
        }
        bankMessage->setText(tr("This file is not a sound bank."));
        bankMessage->show();
    });
    dialog->open();
}

void Preferences::downloadOrDelete(const QString &id)
{
    bankMessage->hide();
    if (download->id() == id) download->cancel();
    else if (const QString path = SoundBanks::path(id); !path.isEmpty())
    {
        if (manager.options.soundBank == id) chooseBank(QString());
        QFile::remove(path);
    }
    else for (const SoundBank &bank : SoundBanks::downloadable()) if (bank.id == id) download->start(bank);
    fillBanks();
}

void Preferences::showSection(Section section)
{
    fillDevices();
    updateSeparateChannels();
    show();
    raise();
    activateWindow();
    QTimer::singleShot(0, this, [this, section]() { scroll->verticalScrollBar()->setValue(sections[section]->y() - 20); }); //once the layout is done
}

static void fillPorts(QComboBox *combo, const QStringList &ports, const QString &none, const QString &current)
{
    combo->clear();
    combo->addItem(none, -1);
    for (int i = 0; i < ports.size(); i++)
    {
        const QString &name = ports[i];
        if (name.isEmpty() || name.contains("RtMidi")) continue; //ours
        combo->addItem(name, i);
        if (name == current) combo->setCurrentIndex(combo->count() - 1);
    }
}

void Preferences::fillDevices()
{
    fillBanks();
    fillPorts(inputs, manager.inputPorts(), tr("None"), manager.midiInName);
    fillPorts(outputs, manager.outputPorts(), tr("None"), manager.midiOutName);
    outputs->insertItem(1, tr("Built-in sound"), GameManager::SYNTH_PORT);
    if (manager.isSynthUsed()) outputs->setCurrentIndex(1);
}

void Preferences::updateSeparateChannels()
{
    const QSignalBlocker blocker(separateChannels); //not a choice of the user
    separateChannels->setChecked(manager.isSynthUsed() || manager.options.separateChannels());
    separateChannels->setEnabled(!manager.isSynthUsed()); //it plays all the channels
}

void Preferences::connectDevices()
{
    manager.silence(); //on the previous device
    const bool wasSynthUsed = manager.isSynthUsed();
    manager.connectRTMIDIobjects2ports(inputs->currentData().toInt(), outputs->currentData().toInt());
    if (manager.isSynthUsed() != wasSynthUsed) forwardKeyboard->setChecked(!wasSynthUsed); //a piano plays its keys itself
    updateSeparateChannels();
    emit devicesChanged();
}

void Preferences::addColor(QWidget *section, const QString &name, std::function<QColor &()> color)
{
    QPushButton *swatch = new QPushButton;
    swatch->setObjectName("color " + name);
    swatch->setToolTip(tr("Change this color"));
    swatch->setAccessibleName(name);
    connect(swatch, &QPushButton::clicked, this, [this, name, color]() { chooseColor(name, color); });
    addRow(section, name, swatch);
    swatches.push_back({swatch, color});
}

void Preferences::updateSwatches()
{
    for (auto &[swatch, color] : swatches)
        swatch->setStyleSheet(QString("QPushButton { background: %1; border: 1px solid #55555C; border-radius: 7px; min-height: 26px; min-width: 50px; padding: 0; }"
                                      "QPushButton:hover, QPushButton:focus { border-color: #F4F0E6; }").arg(color().name()));
}

void Preferences::chooseColor(const QString &name, std::function<QColor &()> color)
{
    if (colorDialog) { colorDialog->accept(); colorDialog->deleteLater(); } //keep the color chosen before this one
    const QColor before = color();
    colorDialog = new QColorDialog(before, this);
    colorDialog->setWindowTitle(name);
    colorDialog->setOption(QColorDialog::DontUseNativeDialog, true);
    colorDialog->setOption(QColorDialog::ShowAlphaChannel, true);
    colorDialog->setCurrentColor(before); //with its transparency
    auto apply = [this, color](const QColor &chosen) {
        color() = chosen;
        manager.options.isConfigModified = true;
        updateSwatches();
        emit colorsChanged();
    };
    connect(colorDialog, &QColorDialog::currentColorChanged, this, apply); //the change is visible behind the dialog
    connect(colorDialog, &QDialog::rejected, this, [apply, before]() { apply(before); });
    colorDialog->show();
}
