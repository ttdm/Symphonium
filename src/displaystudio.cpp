#include "displaystudio.h"
#include "displayarea.h"
#include "theme.h"
#include "widgets.h"

#include <QButtonGroup>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

static const double EXAMPLE_BEAT = 60. / 90, EXAMPLE_LENGTH = 16 * EXAMPLE_BEAT; // in seconds
static const double PASSAGE = 12, MIN_PASSAGE = 4;

// An invented bass line of 4 measures, three times: its repeats follow each other without a jump
static SharedNotes exampleNotes(int semitones)
{
    struct Line { double beat, length; int pitch; };
    static const Line lines[] = {
        {0, 0.9, 31}, {1, 0.45, 35}, {1.5, 0.45, 36}, {2, 0.9, 40}, {3, 0.45, 41}, {3.5, 0.45, 40},
        {4, 1.4, 36}, {5.5, 0.45, 40}, {6, 0.9, 45}, {7, 0.45, 47}, {7.5, 0.45, 45},
        {8, 0.9, 33}, {9, 0.45, 36}, {9.5, 0.45, 40}, {10, 0.9, 45}, {11, 0.45, 48}, {11.5, 0.45, 45},
        {12, 0.9, 41}, {13, 0.45, 40}, {13.5, 0.45, 36}, {14, 1.7, 35}};
    auto notes = std::make_shared<SongNotes>();
    for (int turn = 0; turn < 3; turn++)
        for (const Line &line : lines)
            notes->push_back({0, line.pitch + semitones, turn * EXAMPLE_LENGTH + line.beat * EXAMPLE_BEAT, turn * EXAMPLE_LENGTH + (line.beat + line.length) * EXAMPLE_BEAT});
    return notes;
}

DisplayStudio::DisplayStudio(GameManager &manager) : manager(manager)
{
    setObjectName("displayStudio");
    setWidgetResizable(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFocusPolicy(Qt::NoFocus);
    setFixedWidth(300);
    for (int i = 0; i < 12; i++) exampleMeasures.push_back({i * 4 * EXAMPLE_BEAT, i % 4 + 1, 4});

    QWidget *page = new QWidget;
    content = new QVBoxLayout(page);
    content->setContentsMargins(16, 12, 16, 16);
    content->setSpacing(6);

    QLabel *title = new QLabel(tr("Display"));
    title->setProperty("section", true);
    QToolButton *close = new QToolButton;
    close->setObjectName("closeStudio");
    close->setIcon(Theme::icon(Theme::Close));
    close->setProperty("flat", true);
    close->setFocusPolicy(Qt::NoFocus);
    close->setToolTip(tr("Close"));
    close->setAccessibleName(close->toolTip());
    connect(close, &QToolButton::clicked, this, &DisplayStudio::closed);
    QHBoxLayout *top = new QHBoxLayout;
    top->addWidget(title, 1);
    top->addWidget(close);
    content->addLayout(top);

    addStyles();
    const auto percent = [](int value) { return QString("%1%").arg(value); };
    addChoice(tr("Timing aid"), "closingFrame", {{tr("None"), 0}, {tr("Closing frame"), 1}}, [this]() { return style().closingFrame; }, [this](int value) { style().closingFrame = value; });
    //: seconds, after a number
    const QString seconds = tr(" s");
    addSlider(tr("Visible time"), "studioVisibleTime", 2, 40, [this]() { return qRound(this->manager.options.visibleTime * 2); },
              [this](int value) { emit visibleTimeChosen(value / 2.); }, [this, seconds](int) { return locale().toString(this->manager.options.visibleTime, 'f', 1) + seconds; });
    addSlider(tr("Acceleration"), "acceleration", 0, 100, [this]() { return style().acceleration; }, [this](int value) { style().acceleration = value; }, percent);
    addSlider(tr("Perspective"), "perspective", 0, 100, [this]() { return style().perspective; }, [this](int value) { style().perspective = value; }, percent);
    addChoice(tr("Strings far away"), "squeezedHeight", {{tr("Spaced out"), 0}, {tr("Close together"), 1}}, [this]() { return style().squeezedHeight; }, [this](int value) { style().squeezedHeight = value; });
    addChoice(tr("Size of the neck"), "neckPart", {{"1/6", 6}, {"1/4", 4}, {"1/3", 3}}, [this]() { return style().neckPart; }, [this](int value) { style().neckPart = value; });
    addSlider(tr("Shadows"), "shadows", 0, 100, [this]() { return style().shadows; }, [this](int value) { style().shadows = value; }, percent);
    addChoice(tr("Lowest string"), "lowestOnTop", {{tr("At the top"), 1}, {tr("At the bottom"), 0}}, [this]() { return style().lowestOnTop; }, [this](int value) { style().lowestOnTop = value; });

    content->addSpacing(8);
    QLabel *help = new QLabel(tr("Play a song to try it with the sound."));
    help->setProperty("soft", true);
    help->setWordWrap(true);
    content->addWidget(help);
    QPushButton *reset = new QPushButton(tr("Reset"));
    reset->setObjectName("resetStudio");
    reset->setFocusPolicy(Qt::NoFocus);
    connect(reset, &QPushButton::clicked, this, [this]() {
        style() = NeckStyle();
        emit visibleTimeChosen(GameOptions().visibleTime);
        changed();
    });
    content->addWidget(reset);
    content->addStretch();
    setWidget(page);
    refresh();
}

NeckStyle &DisplayStudio::style() { return manager.options.neck; }

void DisplayStudio::changed()
{
    manager.options.isConfigModified = true;
    refresh();
}

void DisplayStudio::refresh() { for (const auto &refresher : refreshers) refresher(); }

// ---- Rows ----

void DisplayStudio::addRow(const QString &name, QWidget *widget, QLabel *value)
{
    content->addSpacing(8);
    QHBoxLayout *texts = new QHBoxLayout;
    texts->addWidget(new QLabel(name), 1);
    if (value) texts->addWidget(value);
    content->addLayout(texts);
    widget->setAccessibleName(name);
    content->addWidget(widget);
}

void DisplayStudio::addChoice(const QString &name, const char *id, const QList<std::pair<QString, int>> &choices, std::function<int()> get, std::function<void(int)> set)
{
    QHBoxLayout *layout;
    QFrame *frame = segments(layout);
    frame->setObjectName(id);
    QButtonGroup *group = new QButtonGroup(frame);
    for (const auto &[text, value] : choices)
    {
        QPushButton *button = segment(text);
        group->addButton(button, value);
        layout->addWidget(button, 1);
    }
    connect(group, &QButtonGroup::idClicked, this, [this, set](int value) { set(value); changed(); });
    refreshers.push_back([group, get]() { if (QAbstractButton *button = group->button(get())) button->setChecked(true); });
    addRow(name, frame);
}

void DisplayStudio::addSlider(const QString &name, const char *id, int min, int max, std::function<int()> get, std::function<void(int)> set, std::function<QString(int)> text)
{
    QSlider *slider = new QSlider(Qt::Horizontal);
    slider->setObjectName(id);
    slider->setRange(min, max);
    slider->setPageStep(std::max(1, (max - min) / 10));
    slider->setFocusPolicy(Qt::NoFocus);
    QLabel *value = new QLabel;
    value->setProperty("soft", true);
    connect(slider, &QSlider::valueChanged, this, [this, set](int chosen) { set(chosen); changed(); });
    refreshers.push_back([slider, value, get, text]() {
        const QSignalBlocker blocker(slider);
        slider->setValue(get());
        value->setText(text(get()));
    });
    addRow(name, slider, value);
}

// Starting points: each one sets everything, except what only depends on the habits of the player
void DisplayStudio::addStyles()
{
    NeckStyle wide, simple;
    wide.perspective = 20;
    wide.squeezedHeight = false;
    wide.neckPart = 3;
    simple.closingFrame = false;
    simple.perspective = 80;
    simple.neckPart = 3;
    simple.shadows = 0;

    QHBoxLayout *layout;
    QFrame *frame = segments(layout);
    frame->setObjectName("styles");
    for (const auto &[text, chosen] : {std::pair(tr("Point", "style: the notes come from a point"), NeckStyle()), std::pair(tr("Wide", "style"), wide), std::pair(tr("Simple", "style"), simple)})
    {
        QPushButton *button = segment(text);
        layout->addWidget(button, 1);
        const auto applied = [this, chosen = chosen]() { NeckStyle result = chosen; result.lowestOnTop = style().lowestOnTop; return result; };
        connect(button, &QPushButton::clicked, this, [this, applied]() { style() = applied(); changed(); });
        refreshers.push_back([this, button, applied]() { button->setChecked(style() == applied()); });
    }
    addRow(tr("Styles"), frame);
}

// ---- Demonstration ----

void DisplayStudio::showEvent(QShowEvent *event)
{
    refresh();
    songNotes.reset(); // look for a passage again
    QScrollArea::showEvent(event);
}

// From the measure where the song is stopped, or else from its first note
void DisplayStudio::findPassage()
{
    if (songNotes == manager.songNotes && track == manager.selectedTrack && songTime == manager.songTime) return;
    songNotes = manager.songNotes;
    track = manager.selectedTrack;
    songTime = manager.songTime;
    clock.start();

    begin = std::max(0., songTime);
    for (const Measure &measure : manager.measures) if (measure.time <= songTime + 0.01) begin = measure.time;
    double first = -1, last = 0;
    bool isPassageEmpty = true;
    if (manager.isMidiSelectedFileValid)
        for (const SongNote &note : *songNotes)
        {
            if (note.isPercussion() || (track != 0 && note.track != track - 1)) continue;
            if (first < 0 || note.start < first) first = note.start;
            last = std::max(last, note.end);
            if (note.start >= begin && note.start < begin + PASSAGE) isPassageEmpty = false;
        }
    if (isPassageEmpty || last - begin < MIN_PASSAGE) begin = std::max(0., first);
    length = first < 0 ? 0 : std::clamp(last - begin, MIN_PASSAGE, PASSAGE) + EXAMPLE_BEAT;
}

void DisplayStudio::showDemo(DisplayArea &display)
{
    findPassage();
    const double elapsed = clock.elapsed() / 1000.;
    if (length > 0)
    {
        display.showPassage(begin - EXAMPLE_BEAT + std::fmod(elapsed * manager.RTFactor, length), manager.measures);
        return;
    }
    const int semitones = manager.options.instrument == "guitar" ? 12 : 0;
    if (!example || (*example)[0].pitch != 31 + semitones) example = exampleNotes(semitones);
    display.showPassage(EXAMPLE_LENGTH + std::fmod(elapsed, EXAMPLE_LENGTH), exampleMeasures, example);
}
