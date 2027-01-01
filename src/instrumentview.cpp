#include "instrumentview.h"

#include <QPainter>

#include <algorithm>

const QColor InstrumentView::wrongNoteColor(220, 30, 30);
const InstrumentView::ReviewColors InstrumentView::reviewColors = {"#E4DFD2", "#D98A12", "#4A90F0", "#E0405A", "#8A8A90"};

QColor Scene::trackColor(int track) const
{
    return trackColors.at(std::min(track, int(trackColors.size()) - 1)); // the last color is for "track 8 or more"
}

QColor Scene::lineColor(int alpha) const
{
    QColor color = backgroundColor.lightness() > 128 ? Qt::black : Qt::white;
    color.setAlpha(alpha);
    return color;
}

// ---- Review mode ----

void InstrumentView::readReview(const Scene &scene)
{
    if (review == scene.review && reviewedNotes == scene.notes) return;
    review = scene.review;
    reviewedNotes = scene.notes;
    results.assign(review ? reviewedNotes->size() : 0, nullptr);
    extras.clear();
    if (!review) return;
    for (const NoteResult &result : review->results)
    {
        if (result.kind == NoteKind::Extra) { if (playedNote(result) && std::isfinite(playedNote(result)->time)) extras.push_back(&result); }
        else if (result.expected >= 0 && result.expected < int(results.size())) results[result.expected] = &result;
    }
    std::stable_sort(extras.begin(), extras.end(), [this](const NoteResult *a, const NoteResult *b) { return playedNote(*a)->time < playedNote(*b)->time; });
}

const PlayedNote *InstrumentView::playedNote(const NoteResult &result) const
{
    return review && result.played >= 0 && result.played < int(review->played.size()) ? &review->played[result.played] : nullptr;
}

bool InstrumentView::isOff(const NoteResult &result)
{
    return result.kind == NoteKind::Correct && std::abs(result.timing) > ON_TIME; // false if it is NAN
}

QColor InstrumentView::colorOf(const NoteResult &result)
{
    switch (result.kind)
    {
        case NoteKind::Correct: return !isOff(result) ? reviewColors.onTime : result.timing > 0 ? reviewColors.late : reviewColors.early;
        case NoteKind::Uncertain: return reviewColors.uncertain;
        case NoteKind::WrongPitch: case NoteKind::Missed: case NoteKind::Extra: break;
    }
    return reviewColors.mistake;
}

QString InstrumentView::timingText(const NoteResult &result)
{
    if (!isOff(result)) return QString();
    return (result.timing > 0 ? "+" : "\u2212") + QString::number(std::lround(std::abs(result.timing) * 1000));
}

QString InstrumentView::noteName(int pitch)
{
    static const char *const names[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    return names[(pitch % 12 + 12) % 12];
}

void InstrumentView::paintCross(QPainter *painter, const QPointF &center, qreal radius)
{
    for (const QPen &pen : {QPen(QColor(27, 27, 30), 5, Qt::SolidLine, Qt::RoundCap), QPen(reviewColors.mistake, 2.5, Qt::SolidLine, Qt::RoundCap)}) // visible on a note too
    {
        painter->setPen(pen);
        painter->drawLine(center + QPointF(-radius, -radius), center + QPointF(radius, radius));
        painter->drawLine(center + QPointF(-radius, radius), center + QPointF(radius, -radius));
    }
}
