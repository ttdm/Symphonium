#include "reviewpanel.h"
#include "displayarea.h"
#include "instrumentview.h"
#include "theme.h"
#include "widgets.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QTableWidget>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <set>

static const InstrumentView::ReviewColors &colors = InstrumentView::reviewColors;
static const QChar MINUS(0x2212), DASH(0x2013);

// "C4"
static QString pitchName(int pitch)
{
    //: The names of the 12 notes, separated by spaces
    const QStringList names = QCoreApplication::translate("ReviewPanel", "C C# D D# E F F# G G# A A# B").split(' ');
    return names.value(pitch % 12) + QString::number(pitch / 12 - 1);
}

static QString milliseconds(double seconds)
{
    //: milliseconds
    return QCoreApplication::translate("ReviewPanel", "%1 ms").arg(std::lround(std::abs(seconds) * 1000));
}

static QString signedNumber(double value) { return (value < 0 ? MINUS : QChar('+')) + QString::number(std::lround(std::abs(value))); }

static double valueOf(const NoteResult &result, bool isLevel) { return isLevel ? result.level : result.timing; }
static bool isMistake(const NoteResult &result) { return result.kind == NoteKind::WrongPitch || result.kind == NoteKind::Missed || result.kind == NoteKind::Extra; }

// ---- Legend ----

// The meaning of the colors, on several lines if it has to
class ReviewLegend : public QWidget
{
public:
    void setLevels(bool on)
    {
        const auto text = [](const char *source) { return QCoreApplication::translate("ReviewPanel", source); };
        entries.clear();
        if (on)
        {
            entries.push_back({Square, colors.onTime, text(QT_TRANSLATE_NOOP("ReviewPanel", "Well balanced (±%1)")).arg(BALANCED)});
            entries.push_back({Square, colors.late, text(QT_TRANSLATE_NOOP("ReviewPanel", "Too loud"))});
            entries.push_back({Square, colors.early, text(QT_TRANSLATE_NOOP("ReviewPanel", "Too quiet"))});
        }
        else
        {
            entries.push_back({Square, colors.onTime, text(QT_TRANSLATE_NOOP("ReviewPanel", "On time (±%1)")).arg(milliseconds(ON_TIME))});
            entries.push_back({Square, colors.late, text(QT_TRANSLATE_NOOP("ReviewPanel", "Late"))});
            entries.push_back({Square, colors.early, text(QT_TRANSLATE_NOOP("ReviewPanel", "Early"))});
        }
        entries.push_back({Dashes, colors.mistake, text(QT_TRANSLATE_NOOP("ReviewPanel", "Missed"))});
        entries.push_back({Cross, colors.mistake, text(QT_TRANSLATE_NOOP("ReviewPanel", "Wrong or extra"))});
        if (hasUncertain) entries.push_back({Square, colors.uncertain, text(QT_TRANSLATE_NOOP("ReviewPanel", "Not sure"))});
        if (!on)
        {
            entries.push_back({Line, Theme::ivory, text(QT_TRANSLATE_NOOP("ReviewPanel", "Trend"))});
            entries.push_back({Moment, Qt::white, text(QT_TRANSLATE_NOOP("ReviewPanel", "When it was played"))});
        }
        arrange();
        update();
    }
    bool hasUncertain = false;

protected:
    void resizeEvent(QResizeEvent *) override { arrange(); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        for (const Entry &entry : entries)
        {
            const QRectF box(entry.position.x(), entry.position.y() + 5, 10, 10);
            p.setPen(Qt::NoPen);
            p.setBrush(entry.color);
            if (entry.shape == Square) p.drawRoundedRect(box, 3, 3);
            if (entry.shape == Line) p.drawRect(QRectF(box.left() - 1, box.center().y(), 12, 1.5));
            if (entry.shape == Moment) p.drawRect(QRectF(box.left() - 2, box.center().y() - 1, 14, 2.5));
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(entry.color, entry.shape == Cross ? 2 : 1.6, entry.shape == Dashes ? Qt::DashLine : Qt::SolidLine));
            if (entry.shape == Dashes) p.drawRoundedRect(box, 3, 3);
            if (entry.shape == Cross)
            {
                p.drawLine(box.topLeft() + QPointF(1, 1), box.bottomRight() - QPointF(1, 1));
                p.drawLine(box.topRight() + QPointF(-1, 1), box.bottomLeft() + QPointF(1, -1));
            }
            p.setPen(Theme::softText);
            p.drawText(QPointF(box.right() + 6, entry.position.y() + 15), entry.text);
        }
    }

private:
    enum Shape { Square, Dashes, Cross, Line, Moment };
    struct Entry { Shape shape; QColor color; QString text; QPointF position{}; };
    std::vector<Entry> entries;
    void arrange()
    {
        double x = 14, y = 0;
        for (Entry &entry : entries)
        {
            const double width = 16 + fontMetrics().horizontalAdvance(entry.text);
            if (x > 14 && x + width > this->width() - 14) { x = 14; y += 20; }
            entry.position = {x, y};
            x += width + 14;
        }
        setFixedHeight(int(y) + 26);
    }
};

// ---- Timeline ----

ReviewTimeline::ReviewTimeline()
{
    setObjectName("reviewTimeline");
    setFixedHeight(190);
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
}

void ReviewTimeline::setContent(Content newContent)
{
    content = std::move(newContent);
    background = QPixmap();
    update();
}

void ReviewTimeline::setPeriod(double newBegin, double newLength)
{
    if (begin == newBegin && length == newLength) return;
    begin = newBegin;
    length = newLength;
    update();
}

QRectF ReviewTimeline::plot() const
{
    const double left = std::max(64, fontMetrics().horizontalAdvance(QString("+%1").arg(milliseconds(0.1))) + 14);
    return QRectF(left, 8, std::max(1., width() - left - 10), height() - 42);
}

double ReviewTimeline::xAt(double time) const { return plot().left() + (content.duration > 0 ? time / content.duration : 0) * plot().width(); }

void ReviewTimeline::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::FontChange || event->type() == QEvent::PaletteChange) background = QPixmap();
    QWidget::changeEvent(event);
}

void ReviewTimeline::paintBackground()
{
    const double ratio = devicePixelRatioF();
    background = QPixmap(size() * ratio);
    background.setDevicePixelRatio(ratio);
    background.fill(Theme::window);
    points.clear();
    QPainter p(&background);
    p.setRenderHint(QPainter::Antialiasing);
    p.setFont(font());
    const QRectF area = plot();
    const double labels = area.left() - 6, max = content.isLevelReview ? 40 : 0.2;
    const auto yAt = [&](double value) { return area.center().y() - std::clamp(value / max, -1., 1.) * area.height() / 2; };
    const auto label = [&](double y, const QString &text) { p.drawText(QRectF(0, y - 10, labels, 20), Qt::AlignRight | Qt::AlignVCenter, text); };

    const bool isEmpty = content.isLevelReview && !content.hasLevels;
    if (!isEmpty) for (const ReviewSummary::Passage &passage : content.passages)
        p.fillRect(QRectF(xAt(passage.begin), area.top(), xAt(passage.end) - xAt(passage.begin), area.height()), QColor(244, 240, 230, 28));

    if (isEmpty)
    {
        p.setPen(Theme::softText);
        p.drawText(area, Qt::AlignCenter | Qt::TextWordWrap, QCoreApplication::translate("ReviewPanel", "Nothing to compare: all the notes of this file, or of your keyboard, have the same volume."));
    }
    else
    {
        for (const double line : {-1., -0.5, 0., 0.5, 1.})
        {
            const double value = line * (content.isLevelReview ? CLEARLY_UNBALANCED : CLEARLY_OFF);
            p.fillRect(QRectF(area.left(), std::round(yAt(value)), area.width(), 1), QColor(255, 255, 255, line == 0 ? 85 : 20));
            p.setPen(Theme::softText);
            if (line != 0) label(yAt(value), content.isLevelReview ? signedNumber(value) : (value > 0 ? QChar('+') : MINUS) + milliseconds(value));
        }
        p.setPen(Qt::NoPen);
        for (const ReviewRow &row : content.rows)
        {
            const double value = valueOf(*row.result, content.isLevelReview);
            if (row.result->kind == NoteKind::Missed || row.result->kind == NoteKind::Extra || std::isnan(value)) continue;
            const bool isOff = std::abs(value) > (content.isLevelReview ? BALANCED : ON_TIME), isUncertain = row.result->kind == NoteKind::Uncertain;
            QColor color = isMistake(*row.result) ? colors.mistake : isUncertain ? colors.uncertain : !isOff ? colors.onTime : value > 0 ? colors.late : colors.early;
            color.setAlphaF(color == colors.onTime || isUncertain ? 0.5 : 0.95);
            const QPointF point(xAt(row.time), yAt(value));
            p.setBrush(color);
            p.drawEllipse(point, 2.6, 2.6);
            points.push_back({point, &row});
        }
        if (!content.isLevelReview)
        {
            QPainterPath trend;
            double last = -INFINITY;
            for (const ReviewRow &row : content.rows)
            {
                if (std::isnan(row.result->trend) || row.time - last < 0.6) continue;
                const QPointF point(xAt(row.time), yAt(row.result->trend));
                if (std::isinf(last)) trend.moveTo(point);
                else trend.lineTo(point);
                last = row.time;
            }
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(Theme::ivory, 1.5));
            p.drawPath(trend);
        }
    }

    const double mistakes = area.bottom() + 9, scale = height() - 12;
    p.setPen(Theme::softText);
    label(mistakes, QCoreApplication::translate("ReviewPanel", "mistakes"));
    for (const ReviewRow &row : content.rows)
    {
        if (!isMistake(*row.result)) continue;
        p.fillRect(QRectF(xAt(row.time) - 1, mistakes - 5, 2, 10), colors.mistake);
        points.push_back({QPointF(xAt(row.time), mistakes), &row});
    }

    // The numbers of the measures, or the time if there are none. Only when there is enough room
    if (!content.measures.empty()) label(scale, QCoreApplication::translate("ReviewPanel", "measure"));
    double free = area.left() - 10;
    const auto mark = [&](double time, const QString &text) {
        const double width = p.fontMetrics().horizontalAdvance(text), x = std::min(xAt(time), this->width() - width / 2 - 2);
        if (x - width / 2 < free) return;
        p.drawText(QRectF(x - width / 2 - 1, scale - 10, width + 2, 20), Qt::AlignCenter, text);
        free = x + width / 2 + 24;
    };
    if (!content.measures.empty())
    {
        const size_t count = content.measures.size();
        const int step = count <= 20 ? 2 : count <= 50 ? 5 : count <= 100 ? 10 : count <= 250 ? 20 : 50;
        for (const Measure &measure : content.measures) if (measure.number == 1 || measure.number % step == 0) mark(measure.time, QString::number(measure.number));
    }
    else
    {
        const int step = content.duration <= 180 ? 10 : 30;
        for (int time = 0; time < content.duration; time += step) mark(time, timeText(time));
    }
}

void ReviewTimeline::paintEvent(QPaintEvent *)
{
    if (background.isNull() || background.deviceIndependentSize().toSize() != size() || background.devicePixelRatio() != devicePixelRatioF()) paintBackground();
    QPainter p(this);
    p.drawPixmap(0, 0, background);
    const QRectF area = plot();
    const double left = std::clamp(xAt(begin), area.left(), area.right() - 4), right = std::clamp(xAt(begin + length), left + 4, area.right());
    p.setPen(Theme::ivory);
    p.drawRect(QRectF(left, area.top(), right - left, area.height()).toRect());
}

void ReviewTimeline::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton || content.duration <= 0) return;
    emit timeChosen(std::clamp((event->position().x() - plot().left()) / plot().width(), 0., 1.) * content.duration);
}

void ReviewTimeline::mouseMoveEvent(QMouseEvent *event)
{
    if (event->buttons() & Qt::LeftButton)
    {
        if (content.duration > 0) emit timeChosen(std::clamp((event->position().x() - plot().left()) / plot().width(), 0., 1.) * content.duration);
        return;
    }
    const ReviewRow *closest = nullptr;
    double smallest = 100;
    for (const auto &[point, row] : points)
    {
        const QPointF distance = point - event->position();
        if (QPointF::dotProduct(distance, distance) >= smallest) continue;
        smallest = QPointF::dotProduct(distance, distance);
        closest = row;
    }
    if (closest && describe) QToolTip::showText(event->globalPosition().toPoint() + QPoint(8, 4), describe(*closest).join('\n'), this);
    else QToolTip::hideText();
}

// ---- Panel ----

static QFrame *segments(QHBoxLayout *&layout)
{
    QFrame *frame = new QFrame;
    frame->setProperty("segments", true);
    layout = new QHBoxLayout(frame);
    layout->setContentsMargins(3, 3, 3, 3);
    layout->setSpacing(0);
    return frame;
}

static QPushButton *segment(const QString &text)
{
    QPushButton *button = new QPushButton(text);
    button->setCheckable(true);
    button->setFocusPolicy(Qt::NoFocus);
    return button;
}

static QLabel *label(const QString &text, const char *property = nullptr)
{
    QLabel *result = new QLabel(text);
    result->setTextFormat(Qt::PlainText); // may contain the name of a track
    result->setWordWrap(true);
    if (property) result->setProperty(property, true);
    return result;
}

ReviewPanel::ReviewPanel(GameManager &manager, DisplayArea *displayArea) : manager(manager), displayArea(displayArea)
{
    setObjectName("reviewPanel");
    summaryArea = new QScrollArea;
    summaryArea->setObjectName("reviewSummary");
    summaryArea->setFixedWidth(316);
    summaryArea->setWidgetResizable(true);
    summaryArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    summaryArea->setFocusPolicy(Qt::NoFocus); // it would use the arrows

    QHBoxLayout *tabLayout;
    QFrame *tabBox = segments(tabLayout);
    tabs = new QButtonGroup(this);
    const QStringList names = {tr("Time"), tr("Volume"), tr("List of mistakes")};
    for (int i = 0; i < names.size(); i++)
    {
        QPushButton *button = segment(names[i]);
        tabs->addButton(button, i);
        tabLayout->addWidget(button);
    }
    tabs->button(Timings)->setChecked(true);
    connect(tabs, &QButtonGroup::idClicked, this, [this](int id) { tab = id; reload(); });

    removeOffset = new QCheckBox;
    removeOffset->setObjectName("removeOffset");
    removeOffset->setFocusPolicy(Qt::NoFocus);
    connect(removeOffset, &QCheckBox::toggled, this, [this](bool on) {
        this->manager.isOffsetRemoved = on;
        reload();
    });

    trackButtons = segments(trackLayout);
    trackButtons->setObjectName("reviewTracks");

    tools = new QWidget;
    QHBoxLayout *toolLayout = new QHBoxLayout(tools);
    toolLayout->setContentsMargins(14, 10, 14, 10);
    toolLayout->setSpacing(14);
    toolLayout->addWidget(tabBox);
    toolLayout->addWidget(removeOffset);
    toolLayout->addStretch();
    toolLayout->addWidget(trackButtons);

    legend = new ReviewLegend;
    timeline = new ReviewTimeline;
    timeline->describe = [this](const ReviewRow &row) { return describe(row, false); };
    connect(timeline, &ReviewTimeline::timeChosen, this, [this](double time) { goTo(time - this->manager.options.visibleTime / 2); });

    mistakes = new QTableWidget(0, 3);
    mistakes->setObjectName("reviewMistakes");
    mistakes->setHorizontalHeaderLabels({tr("Where"), tr("Note"), tr("What happened")});
    mistakes->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    mistakes->horizontalHeader()->setSectionsClickable(false);
    mistakes->horizontalHeader()->setStretchLastSection(true);
    mistakes->horizontalHeader()->setDefaultSectionSize(200);
    mistakes->verticalHeader()->hide();
    mistakes->verticalHeader()->setDefaultSectionSize(32);
    mistakes->setShowGrid(false);
    mistakes->setEditTriggers(QAbstractItemView::NoEditTriggers);
    mistakes->setSelectionBehavior(QAbstractItemView::SelectRows);
    mistakes->setSelectionMode(QAbstractItemView::SingleSelection);
    connect(mistakes, &QTableWidget::cellActivated, this, [this](int row) { emit mistakes->cellClicked(row, 0); });
    connect(mistakes, &QTableWidget::cellClicked, this, [this](int row) {
        const double time = mistakes->item(row, 0)->data(Qt::UserRole).toDouble();
        tabs->button(Timings)->setChecked(true);
        tab = Timings;
        reload();
        goTo(time - 1);
    });

    empty = label(QString(), "soft");
    empty->setObjectName("reviewEmpty");
    empty->setAlignment(Qt::AlignCenter);
    empty->setMargin(16);

    QVBoxLayout *right = new QVBoxLayout;
    right->setSpacing(0);
    right->addWidget(empty);
    right->addWidget(tools);
    right->addWidget(legend);
    right->addWidget(timeline);
    right->addWidget(displayArea, 1);
    right->addWidget(mistakes, 1);
    QHBoxLayout *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(summaryArea);
    layout->addLayout(right, 1);

    displayArea->setMouseTracking(true);
    displayArea->installEventFilter(this);
    reload();
}

void ReviewPanel::setOn(bool on)
{
    if (isOn == on) return;
    isOn = on;
    shown = nullptr;
    refresh();
}

void ReviewPanel::refresh()
{
    if (!isOn || shown != manager.reviewed)
    {
        manager.reviewedTrack = 0;
        manager.isOffsetRemoved = false;
        const QSignalBlocker blocker(removeOffset);
        removeOffset->setChecked(false);
    }
    const auto reviewed = isOn && manager.isMidiSelectedFileValid ? manager.reviewed : nullptr;
    const bool isNew = reviewed && shown != reviewed;
    shown = reviewed;
    if (isNew) showTracks();
    reload();
    if (!isNew) return;
    const ReviewSummary &summary = shown->summary;
    goTo(!summary.passages.empty() ? summary.passages[0].begin - 0.5 : std::isfinite(shown->take.begin) ? shown->take.begin - 0.5 : 0);
}

void ReviewPanel::reload()
{
    manager.isLevelReview = tab == Levels;
    manager.showReview();
    const bool hasReview = isOn && shown;
    for (QWidget *widget : {static_cast<QWidget *>(summaryArea), tools}) widget->setVisible(hasReview);
    for (QWidget *widget : {legend, static_cast<QWidget *>(timeline)}) widget->setVisible(hasReview && tab != Mistakes);
    mistakes->setVisible(hasReview && tab == Mistakes);
    displayArea->setVisible(!mistakes->isVisibleTo(this));
    displayArea->setHighlighted(nullptr);
    empty->setVisible(isOn && !shown && manager.isMidiSelectedFileValid);
    if (!hasReview) { followSong(); return; }

    findRows();
    removeOffset->setVisible(tab != Levels && !std::isnan(shown->summary.offset));
    //: %1 is a duration, like "32 ms"
    removeOffset->setText(tr("Remove my usual difference (%1)").arg(milliseconds(shown->summary.offset)));
    ReviewLegend *colorsLegend = static_cast<ReviewLegend *>(legend);
    colorsLegend->hasUncertain = shown->summary.uncertain > 0;
    colorsLegend->setLevels(tab == Levels);
    timeline->setContent({rows, manager.review, shown->summary.passages, manager.measures, manager.songDuration, tab == Levels, shown->summary.hasLevels});
    showSummary();
    if (tab == Mistakes) showMistakes();
    followSong();
}

// The results of the chosen track, by time
void ReviewPanel::findRows()
{
    rows.clear();
    const SongNotes &notes = *manager.songNotes;
    const Review &review = *manager.review;
    std::vector<bool> wasExpected(notes.size());
    for (const NoteResult &result : review.results) if (result.expected >= 0) wasExpected[result.expected] = true;
    for (const NoteResult &result : review.results)
    {
        ReviewRow row{&result, 0, 0, -1};
        if (result.expected >= 0)
        {
            const SongNote &note = notes[result.expected];
            row = {&result, note.start, note.transposed(shown->take.transpose), note.track};
        }
        else
        {
            const PlayedNote &played = review.played[result.played];
            row = {&result, played.time, played.pitch, closestTrack(played, notes, shown->take.transpose, [&](size_t i) { return wasExpected[i]; })};
        }
        if (manager.reviewedTrack == 0 || row.track == manager.reviewedTrack - 1) rows.push_back(row);
    }
    std::stable_sort(rows.begin(), rows.end(), [](const ReviewRow &a, const ReviewRow &b) { return a.time != b.time ? a.time < b.time : a.pitch < b.pitch; });
    // two tracks in unison are a single key press
    rows.erase(std::unique(rows.begin(), rows.end(), [](const ReviewRow &a, const ReviewRow &b) {
        return a.result->expected >= 0 && b.result->expected >= 0 && a.pitch == b.pitch && a.result->played == b.result->played && std::abs(a.time - b.time) < 0.03;
    }), rows.end());
}

void ReviewPanel::followSong()
{
    timeline->setPeriod(manager.songTime, manager.options.visibleTime);
    if (!isOn || shown) return;
    const QString text = manager.isReviewing() ? tr("Comparing what you played with the song...") : tr("Nothing to review yet: choose Play, then play this song.");
    if (empty->text() != text) empty->setText(text);
}

void ReviewPanel::goTo(double time)
{
    manager.seek(std::clamp(time, 0., std::max(0., manager.songDuration - manager.options.visibleTime + 1)));
    followSong();
}

void ReviewPanel::step(double periods) { goTo(manager.songTime + periods * manager.options.visibleTime); }

// ---- Tracks ----

void ReviewPanel::showTracks()
{
    while (QLayoutItem *item = trackLayout->takeAt(0))
    {
        delete item->widget();
        delete item;
    }
    const std::vector<ReviewSummary::Part> &parts = shown->summary.parts;
    trackButtons->setVisible(parts.size() > 1);
    if (parts.size() <= 1) return;
    const auto name = [this](int track) {
        const QString text = manager.trackName(track);
        return text.isEmpty() ? QCoreApplication::translate("Symphonium", "Track %1").arg(track) : text;
    };
    const auto choose = [this](int track) {
        manager.reviewedTrack = track;
        reload();
    };
    if (parts.size() > 3)
    {
        QComboBox *list = new ComboBox;
        list->setFocusPolicy(Qt::NoFocus);
        list->setMaximumWidth(230);
        list->addItem(QCoreApplication::translate("Symphonium", "All tracks"), 0);
        for (const ReviewSummary::Part &part : parts) list->addItem(name(part.track), part.track + 1);
        connect(list, &QComboBox::activated, this, [list, choose](int index) { choose(list->itemData(index).toInt()); });
        trackLayout->addWidget(list);
        return;
    }
    QButtonGroup *group = new QButtonGroup(trackButtons);
    const auto add = [&](const QString &text, int track) {
        QPushButton *button = segment(trackButtons->fontMetrics().elidedText(text, Qt::ElideRight, 110).replace('&', "&&"));
        button->setToolTip("<p>" + text.toHtmlEscaped() + "</p>"); // it may be cut in the button
        button->setChecked(track == manager.reviewedTrack);
        group->addButton(button, track);
        trackLayout->addWidget(button);
    };
    add(tr("All"), 0);
    for (const ReviewSummary::Part &part : parts) add(name(part.track), part.track + 1);
    connect(group, &QButtonGroup::idClicked, this, choose);
}

// ---- Summary ----

void ReviewPanel::showSummary()
{
    const ReviewSummary &summary = shown->summary;
    QWidget *content = new QWidget;
    QVBoxLayout *layout = new QVBoxLayout(content);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(0);
    const auto title = [&](const QString &text) {
        if (layout->count()) layout->addSpacing(18);
        layout->addWidget(label(text, "section"));
        layout->addSpacing(6);
    };
    const auto fact = [&](const QString &name, const QString &value, const QString &help = QString()) {
        QGridLayout *grid = new QGridLayout;
        grid->setContentsMargins(0, 4, 0, 4);
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(0);
        grid->setColumnStretch(0, 1);
        QLabel *number = label(value, "section");
        number->setWordWrap(false);
        grid->addWidget(label(name), 0, 0);
        grid->addWidget(number, 0, 1, Qt::AlignRight | Qt::AlignTop);
        if (!help.isEmpty()) grid->addWidget(label(help, "small"), 1, 0, 1, 2);
        layout->addLayout(grid);
    };

    std::set<int> onTime; // a key press can play two notes in unison
    for (const NoteResult &result : manager.review->results) if (result.kind == NoteKind::Correct && std::abs(result.timing) <= ON_TIME) onTime.insert(result.played);
    title(tr("Notes"));
    //: %1 and %2 are numbers of notes
    fact(tr("Right"), tr("%1 of %2").arg(summary.correct).arg(summary.expected - summary.uncertain), tr("%1 within %2").arg(onTime.size()).arg(milliseconds(ON_TIME)));
    fact(tr("Wrong"), QString::number(summary.wrongPitch));
    fact(tr("Missed"), QString::number(summary.missed));
    fact(tr("Extra"), QString::number(summary.extra));
    if (summary.uncertain) fact(tr("Not sure"), QString::number(summary.uncertain), tr("Not heard well enough: they are not counted"));
    if (summary.octaves) layout->addWidget(label(summary.octaves > 0 ? tr("You played in a higher octave: the notes are still right.") : tr("You played in a lower octave: the notes are still right."), "soft"));

    if (!std::isnan(summary.offset))
    {
        title(tr("Time"));
        fact(summary.offset >= 0 ? tr("Usually late by") : tr("Usually early by"), milliseconds(summary.offset), tr("A part of it may come from your devices"));
        if (!std::isnan(summary.regularity)) fact(tr("Regularity"), QString::fromUtf8("± ") + milliseconds(summary.regularity), tr("Variation from one note to another"));
    }

    title(tr("Volume"));
    if (!summary.hasLevels) layout->addWidget(label(tr("Nothing to compare: all the notes of this file, or of your keyboard, have the same volume."), "soft"));
    else
    {
        fact(tr("Contrasts"), tr("%1%").arg(std::lround(summary.dynamics * 100)), tr("Compared to those of the song"));
        if (summary.parts.size() == 2)
        {
            const double difference = summary.parts[1].level - summary.parts[0].level;
            const QString name = manager.trackName(summary.parts[1].track);
            if (std::abs(difference) >= 5)
                fact(tr("Balance of the tracks"), signedNumber(difference), (difference > 0 ? tr("A bit too loud: %1") : tr("A bit too quiet: %1")).arg(name.isEmpty() ? QString::number(summary.parts[1].track) : name));
        }
    }

    title(tr("Passages to work on"));
    if (summary.passages.empty()) layout->addWidget(label(tr("Nothing stands out: the mistakes are isolated."), "soft"));
    for (const ReviewSummary::Passage &passage : summary.passages)
    {
        QFrame *card = new QFrame;
        card->setObjectName("passage");
        QVBoxLayout *box = new QVBoxLayout(card);
        box->setContentsMargins(12, 10, 12, 10);
        box->setSpacing(1);
        const bool hasBars = passage.firstBar >= 0;
        const QString place = !hasBars ? QString("%1 %2 %3").arg(timeText(passage.begin), DASH, timeText(passage.end))
                            : passage.firstBar == passage.lastBar ? tr("Measure %1").arg(passage.firstBar) : tr("Measures %1 to %2").arg(passage.firstBar).arg(passage.lastBar);
        box->addWidget(label(place, "section"));
        QStringList counts;
        if (passage.missed) counts << tr("missed: %1").arg(passage.missed);
        if (passage.wrongPitch) counts << tr("wrong: %1").arg(passage.wrongPitch);
        if (passage.extra) counts << tr("extra: %1").arg(passage.extra);
        if (counts.isEmpty()) counts << tr("irregular");
        box->addWidget(label(counts.join(", "), "soft"));
        box->addSpacing(7);
        QPushButton *again = new QPushButton(tr("Replay at %1%").arg(70)), *show = new QPushButton(tr("Show"));
        again->setProperty("main", true);
        QHBoxLayout *buttons = new QHBoxLayout;
        buttons->setSpacing(6);
        for (QPushButton *button : {again, show})
        {
            button->setFocusPolicy(Qt::NoFocus);
            buttons->addWidget(button);
        }
        buttons->addStretch();
        box->addLayout(buttons);
        connect(again, &QPushButton::clicked, this, [this, passage]() { emit replay(passage.begin, passage.end); });
        connect(show, &QPushButton::clicked, this, [this, passage]() {
            if (tab == Mistakes)
            {
                tab = Timings;
                tabs->button(tab)->setChecked(true);
                reload();
            }
            goTo(passage.begin - 0.3);
        });
        layout->addWidget(card);
        layout->addSpacing(8);
    }
    layout->addStretch();
    if (QWidget *previous = summaryArea->takeWidget()) previous->deleteLater();
    summaryArea->setWidget(content);
}

// ---- Words ----

QString ReviewPanel::placeOf(const ReviewRow &row) const
{
    const Measure *current = nullptr;
    for (const Measure &measure : manager.measures) if (measure.time <= row.time + 0.02) current = &measure;
    return current ? tr("measure %1").arg(current->number) : timeText(std::max(0., row.time));
}

QStringList ReviewPanel::describe(const ReviewRow &row, bool isShort) const
{
    const NoteResult &result = *row.result;
    QStringList lines;
    if (!isShort) lines << QString("%1, %2").arg(pitchName(row.pitch), placeOf(row));
    if (result.kind == NoteKind::Missed) return lines << tr("Not played");
    if (result.kind == NoteKind::Extra) return lines << tr("Extra note");
    if (result.kind == NoteKind::Uncertain) return lines << tr("Not heard well enough");
    if (result.kind == NoteKind::WrongPitch) lines << tr("Played: %1").arg(pitchName(manager.review->played[result.played].pitch));
    if (!std::isnan(result.timing))
    {
        const bool isExact = std::abs(result.timing) < 0.01;
        //: %1 is a duration, like "32 ms"
        if (!isExact || !isShort) lines << (isExact ? tr("On time") : result.timing > 0 ? tr("%1 late").arg(milliseconds(result.timing)) : tr("%1 early").arg(milliseconds(result.timing)));
    }
    if (!std::isnan(result.level))
    {
        const bool isBalanced = std::abs(result.level) <= BALANCED;
        if (!isBalanced) lines << QString("%1 (%2)").arg(result.level > 0 ? tr("Too loud") : tr("Too quiet"), signedNumber(result.level));
        else if (!isShort) lines << tr("Volume in the balance of the song");
    }
    return lines;
}

bool ReviewPanel::isNotable(const ReviewRow &row) const
{
    return isMistake(*row.result) || (row.result->kind == NoteKind::Correct && (std::abs(row.result->timing) > CLEARLY_OFF || std::abs(row.result->level) > CLEARLY_UNBALANCED));
}

void ReviewPanel::showMistakes()
{
    mistakes->setRowCount(0);
    for (const ReviewRow &row : rows)
    {
        if (!isNotable(row)) continue;
        const int line = mistakes->rowCount();
        mistakes->insertRow(line);
        const QStringList texts = {placeOf(row), pitchName(row.pitch), describe(row, true).join(", ")};
        for (int column = 0; column < texts.size(); column++) mistakes->setItem(line, column, new QTableWidgetItem(texts[column]));
        mistakes->item(line, 0)->setData(Qt::UserRole, row.time);
    }
}

bool ReviewPanel::eventFilter(QObject *object, QEvent *event)
{
    if (object != displayArea || !shown || !isOn) return QWidget::eventFilter(object, event);
    if (event->type() == QEvent::Leave) displayArea->setHighlighted(nullptr);
    if (event->type() == QEvent::Wheel) goTo(manager.songTime + static_cast<QWheelEvent *>(event)->angleDelta().y() / 120. * 0.5);
    if (event->type() == QEvent::MouseMove)
    {
        QMouseEvent *mouse = static_cast<QMouseEvent *>(event);
        const NoteResult *result = displayArea->resultAt(mouse->position());
        const auto row = std::find_if(rows.begin(), rows.end(), [result](const ReviewRow &each) { return each.result == result; });
        displayArea->setHighlighted(row != rows.end() ? result : nullptr);
        if (row != rows.end()) QToolTip::showText(mouse->globalPosition().toPoint() + QPoint(8, 4), describe(*row, false).join('\n'), displayArea);
        else QToolTip::hideText();
    }
    return QWidget::eventFilter(object, event);
}
