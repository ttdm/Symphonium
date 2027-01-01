// This class only draw on the "displayArea" (where the "notes are drawn")
// it receive info from pianoLearning and gameManager.

#ifndef DISPLAYAREA_H
#define DISPLAYAREA_H

#include <QWidget>
#include <QColor>
#include <QElapsedTimer>
#include <QImage>
#include <QPoint>
#include <QPen>
#include "MIDIFile/include/MidiFile.h"

#include "gamemanager.h"


class DisplayArea : public QWidget
{
    Q_OBJECT

public:
    DisplayArea(QWidget *parent = 0);
    virtual ~DisplayArea() {};
    bool createInitialDisplay(smf::MidiFile *midifile);
    void getParamsFromManager(GameManager *manager);
    double songTimeShowed;
    QColor keyboardNoteColor;
    QColor backgroundColor;
    QVector<QColor> trackColors;

public slots:
    void animate();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void paintNotes(QPainter *painter);
    void paintMeasures(QPainter *painter);
    void paintOctaves(QPainter *painter);
    void paintEffects(QPainter *painter);
    void paintPiano(QPainter *painter);
    void paintKey(QPainter *painter, int note, const QColor &pressed, int alpha);
    int getPianoHeight();
    int getNoteAreaHeight();
    int whiteKeyIndex(int note);
    int whiteKeyEdge(int index);
    int getNoteX0(int note);
    int getNoteWidth(int note);
    int getHeightForTime(float t);
    bool isBlackKey(int keyId);
    QColor getTrackColor(int track);
    QColor getPressedKeyColor(int note);
    void setOneLoopDisplayParameters();

    bool isMidiSelectedFileValid = false;

    QBrush background;
    int elapsed = 0;

    //display parameters :
    int minNote;
    int maxNote;

    smf::MidiFile *midifile = nullptr;
    int whiteKeySize, blackKeySize, whiteKeyNumber = 52;
    const std::vector<Measure> *measures = nullptr; //null if they are hidden
    std::map<int, QColor> midiCurrentNotes; //notes being played, with the color of their track
    struct NoteEffect { QColor color; double start, elapsed; }; //in seconds
    std::map<int, NoteEffect> noteEffects; //for each note that has one
    std::map<int, double> keyPressTimes; //of the keys being pressed, on the clock below
    QElapsedTimer clock;
    int gameMode = 0;
    std::set<int> currPressedNotes, wrongNotes;

    double songTime;
    int selectedTrack;

    //interval
    bool isIntervalOn;
    double intInitTime, intFinalTime;

    int transpose = 0;
    bool useTrackColorForKeys = false;
    bool showOctaves = true;
    int noteEffect = 0;

};

#endif // DISPLAYAREA_H
