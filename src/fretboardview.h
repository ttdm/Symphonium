// The neck of a bass or a guitar. The notes come from the horizon, straight to their string and their fret:
// a note has to be played when it fills its frame on the neck.

#ifndef FRETBOARDVIEW_H
#define FRETBOARDVIEW_H

#include <QPointF>
#include <QRectF>

#include "fingering.h"
#include "instrument.h"
#include "instrumentview.h"

class FretboardView : public InstrumentView
{
public:
    explicit FretboardView(const Instrument &instrument);
    void paint(QPainter *painter, const QSize &size, const Scene &scene) override;

private:
    void findNotePlaces();
    void setSizes(const QSize &size);

    void paintFloor();
    void paintNeck();
    void paintNotes();
    void paintShadow(const SongNote &note, const Place &place);
    void paintClosingFrame(const SongNote &note, const Place &place, bool isNext);
    void paintFrame(const Place &place, const QColor &color, qreal opacity, qreal line);
    void paintNote(const SongNote &note, const Place &place, const NoteResult *result);
    void paintExtraNotes();
    void paintPressedNotes();
    void paintUnreachableNotes();
    void paintText(const QPointF &center, const QString &text, qreal size, const QColor &color);

    QColor stringColor(int string) const;
    double wayAt(double delay) const; // from 0 on the neck to 1 at the horizon, on the screen
    qreal scaleAt(double delay) const; // of what will be on the neck in this number of seconds
    QPointF project(const QPointF &onNeck, double delay) const;
    qreal fretLeft(int fret) const { return left + (fret - firstFret) * fretWidth; }
    qreal stringY(int string) const;
    QRectF noteRect(const Place &place) const; // on the neck. An open string takes its whole length

    const Instrument instrument;
    std::vector<int> usualTuning;

    //computed when the song, the track or the transposition changes
    SharedNotes placedNotes;
    int placedTranspose = 0, placedTrack = 0;
    std::vector<Place> places; //of each note of the song
    std::vector<int> tuning; //the one of the song if the file gives it
    int unreachable = 0; //number of notes that cannot be played
    int songFirstFret = 1, songLastFret = Instrument::maxFret;

    //only valid while painting
    QPainter *painter = nullptr;
    const Scene *scene = nullptr;
    qreal width = 0, height = 0;
    qreal left = 0, right = 0, top = 0, neckHeight = 0, fretWidth = 0, stringGap = 0;
    int firstFret = 1, lastFret = Instrument::maxFret;
};

#endif // FRETBOARDVIEW_H
