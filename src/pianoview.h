// The notes fall on the keys of a piano.

#ifndef PIANOVIEW_H
#define PIANOVIEW_H

#include <QRectF>

#include <map>

#include "instrumentview.h"

class PianoView : public InstrumentView
{
public:
    void paint(QPainter *painter, const QSize &size, const Scene &scene) override;

private:
    void findRange();
    void setKeySizes();

    void paintOctaves();
    void paintMeasures();
    void paintNotes();
    void paintReviewedNote(const NoteResult &result, const QRectF &rect, qreal radius);
    void paintReviewMarks();
    qreal playedX(int pitch) const; //center of the key, or the side if it is not displayed
    void paintPiano();
    void paintKey(int note, const QColor &pressed, int alpha);

    static bool isBlackKey(int note);
    int whiteKeyIndex(int note) const;
    int whiteKeyEdge(int index) const;
    int noteLeft(int note) const;
    int noteWidth(int note) const;
    int pianoHeight() const;
    int noteAreaHeight() const { return height - pianoHeight(); }
    int timeToY(float t) const;
    QColor pressedKeyColor(int key) const;

    //only valid while painting
    QPainter *painter = nullptr;
    const Scene *scene = nullptr;
    int width = 0, height = 0;

    int minNote = 21, maxNote = 108; //first and last keys, always white
    SharedNotes rangeNotes; //what the range was computed for
    int rangeTranspose = 0;

    int whiteKeyNumber = 52, whiteKeySize = 17, blackKeySize = 11;
    std::map<int, QColor> playedNotes; //notes being played by the song, with the color of their track
};

#endif // PIANOVIEW_H
