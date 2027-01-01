// This class only draw on the "displayArea" (where the "notes are drawn")
// it receive info from pianoLearning and gameManager.

#ifndef DISPLAYAREA_H
#define DISPLAYAREA_H

#include <QWidget>
#include <QColor>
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
    void paintPiano(QPainter *painter);
    int getPianoHeight();
    int getNoteAreaHeight();
    int getNoteX0(int note);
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
    int whiteKeySize, blackKeySize;
    const std::vector<Measure> *measures = nullptr; //null if they are hidden
    std::map<int, QColor> midiCurrentNotes; //notes being played, with the color of their track
    std::set<int> currPressedNotes, wrongNotes;

    double songTime;
    int selectedTrack;

    //interval
    bool isIntervalOn;
    double intInitTime, intFinalTime;

    int transpose = 0;
    bool useTrackColorForKeys = false;

};

#endif // DISPLAYAREA_H
