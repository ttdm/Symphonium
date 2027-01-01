// How the notes of the song are drawn for one kind of instrument: a piano, the neck of a bass...

#ifndef INSTRUMENTVIEW_H
#define INSTRUMENTVIEW_H

#include <QColor>
#include <QPointF>
#include <QSize>
#include <QRectF>
#include <QVector>

#include <set>
#include <vector>

#include "neckstyle.h"
#include "reviewresult.h"
#include "songnotes.h"

class QPainter;
struct Measure;

// Everything a view needs to draw an image. It does not know the game manager.
struct Scene
{
    bool hasSong = false;
    SharedNotes notes = std::make_shared<SongNotes>();
    SharedReview review; // null outside of the Review mode
    bool isLevelReview = false; // the colors and the numbers show the volumes, not the timings
    double time = -2, visibleTime = 5; // in seconds
    int transpose = 0;
    int selectedTrack = 0; // 0 : all of them
    bool isPlayMode = false; // only the player lights the notes of the active tracks, not the song

    bool isLoopOn = false;
    double loopBegin = -1, loopEnd = -1;

    std::set<int> pressedNotes, wrongNotes; // pitches

    const std::vector<Measure> *measures = nullptr; // null if they are hidden
    bool showOctaves = true;   // on a piano
    bool onlySongFrets = true; // on a neck
    NeckStyle neck;
    double beat = 0.6; // length of the current one, in seconds
    QColor backgroundColor, pressedColor;
    QVector<QColor> trackColors;
    bool useTrackColorForKeys = false;

    bool isSelected(const SongNote &note) const { return selectedTrack == 0 || note.track == selectedTrack - 1; }
    bool isInLoop(const SongNote &note) const { return !isLoopOn || (note.start >= loopBegin && note.start <= loopEnd); }
    QColor trackColor(int track) const;
    QColor lineColor(int alpha) const; // visible on the background
};

class InstrumentView
{
public:
    virtual ~InstrumentView() = default;
    virtual void paint(QPainter *painter, const QSize &size, const Scene &scene) = 0; // the background is already painted

    struct ReviewColors { QColor onTime, late, early, mistake, uncertain; };
    static const ReviewColors reviewColors;

    // Where the last paint() drew the results
    const NoteResult *resultAt(const QPointF &position) const; // null if there is none
    QRectF spotOf(const NoteResult *result) const;             // null if it is not visible

protected:
    static const QColor wrongNoteColor;

    // ---- Review mode ----
    void readReview(const Scene &scene); // at the beginning of paint()
    const NoteResult *resultOf(size_t note) const { return note < results.size() ? results[note] : nullptr; } // null: not in what was played
    const std::vector<const NoteResult *> &extraNotes() const { return shownExtras; } // their played note exists
    const PlayedNote *playedNote(const NoteResult &result) const; // null if there is none

    bool isOff(const NoteResult &result) const; // too early or too late, or too quiet or too loud
    bool isLate(const NoteResult &result) const { return !isLevelReview && isOff(result); } // or early
    QColor colorOf(const NoteResult &result) const;
    QString differenceText(const NoteResult &result) const; // in milliseconds, or the volume. Empty if it is right
    static QString noteName(int pitch);
    static void paintCross(QPainter *painter, const QPointF &center, qreal radius);

    void addSpot(const NoteResult *result, const QRectF &rect) { spots.push_back({result, rect}); }
    void addSpot(const NoteResult *result, const QPointF &center, qreal radius) { addSpot(result, QRectF(center.x() - radius, center.y() - radius, 2 * radius, 2 * radius)); }

private:
    std::vector<std::pair<const NoteResult *, QRectF>> spots;
    SharedReview review;
    SharedNotes reviewedNotes;
    void sortResults(const Scene &scene);
    bool isLevelReview = false;
    std::vector<const NoteResult *> results, shownExtras; // results: by note of the song
    std::vector<std::pair<const NoteResult *, int>> extras; // with the track that they look like
    double valueOf(const NoteResult &result) const { return isLevelReview ? result.level : result.timing; }
};

#endif // INSTRUMENTVIEW_H
