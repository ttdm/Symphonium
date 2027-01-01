#include "instrumentview.h"

#include "review.h"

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
    spots.clear();
    isLevelReview = scene.isLevelReview;
    if (review != scene.review || reviewedNotes != scene.notes) sortResults(scene);
    shownExtras.clear();
    for (const auto &[result, track] : extras) if (scene.selectedTrack == 0 || track == scene.selectedTrack - 1) shownExtras.push_back(result);
}

const NoteResult *InstrumentView::resultAt(const QPointF &position) const
{
    for (auto spot = spots.rbegin(); spot != spots.rend(); ++spot) if (spot->second.adjusted(-3, -3, 3, 3).contains(position)) return spot->first; // the last one is above
    return nullptr;
}

QRectF InstrumentView::spotOf(const NoteResult *result) const
{
    for (const auto &[each, rect] : spots) if (each == result) return rect;
    return QRectF();
}

void InstrumentView::sortResults(const Scene &scene)
{
    review = scene.review;
    reviewedNotes = scene.notes;
    results.assign(review ? reviewedNotes->size() : 0, nullptr);
    extras.clear();
    if (!review) return;
    for (const NoteResult &result : review->results)
    {
        if (result.kind == NoteKind::Extra) { if (playedNote(result) && std::isfinite(playedNote(result)->time)) extras.push_back({&result, -1}); }
        else if (result.expected >= 0 && result.expected < int(results.size())) results[result.expected] = &result;
    }
    std::stable_sort(extras.begin(), extras.end(), [this](const auto &a, const auto &b) { return playedNote(*a.first)->time < playedNote(*b.first)->time; });
    for (auto &[result, track] : extras) track = closestTrack(*playedNote(*result), *reviewedNotes, scene.transpose, [this](size_t note) { return resultOf(note) != nullptr; });
}

const PlayedNote *InstrumentView::playedNote(const NoteResult &result) const
{
    return review && result.played >= 0 && result.played < int(review->played.size()) ? &review->played[result.played] : nullptr;
}

bool InstrumentView::isOff(const NoteResult &result) const
{
    return result.kind == NoteKind::Correct && std::abs(valueOf(result)) > (isLevelReview ? BALANCED : ON_TIME); // false if it is NAN
}

QColor InstrumentView::colorOf(const NoteResult &result) const
{
    switch (result.kind)
    {
        case NoteKind::Correct: return !isOff(result) ? reviewColors.onTime : valueOf(result) > 0 ? reviewColors.late : reviewColors.early;
        case NoteKind::Uncertain: return reviewColors.uncertain;
        case NoteKind::WrongPitch: case NoteKind::Missed: case NoteKind::Extra: break;
    }
    return reviewColors.mistake;
}

QString InstrumentView::differenceText(const NoteResult &result) const
{
    if (!isOff(result)) return QString();
    return (valueOf(result) > 0 ? "+" : "\u2212") + QString::number(std::lround(std::abs(valueOf(result)) * (isLevelReview ? 1 : 1000)));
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
