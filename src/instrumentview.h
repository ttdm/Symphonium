// How the notes of the song are drawn for one kind of instrument: a piano, the neck of a bass...

#ifndef INSTRUMENTVIEW_H
#define INSTRUMENTVIEW_H

#include <QColor>
#include <QSize>
#include <QVector>

#include <set>
#include <vector>

#include "songnotes.h"

class QPainter;
struct Measure;

// Everything a view needs to draw an image. It does not know the game manager.
struct Scene
{
    bool hasSong = false;
    SharedNotes notes = std::make_shared<SongNotes>();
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

protected:
    static const QColor wrongNoteColor;
};

#endif // INSTRUMENTVIEW_H
