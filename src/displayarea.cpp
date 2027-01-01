#include "displayarea.h"
#include "theme.h"

#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QTimer>

#include <algorithm>
#include <cmath>

static const int visualOffset = -2; // With a visual small offset, the sound and the visual seems to be better synchronized.
static const QColor wrongNoteColor(220, 30, 30);
static const QColor inactiveKeyColor(130, 130, 130);
static const int keyLine = 2; //height of the line above the piano

DisplayArea::DisplayArea(QWidget *parent) : QWidget(parent)
{
    setAttribute(Qt::WA_StaticContents);
    clock.start();
    QLinearGradient gradient(QPointF(50, -20), QPointF(80, 20));
    gradient.setColorAt(0.0, Qt::white);
    gradient.setColorAt(1.0, QColor(0xa6, 0xce, 0x39));

    backgroundColor = QColor(40, 40, 40);
    background = QBrush(backgroundColor);
    keyboardNoteColor = QColor(0x79, 0x1C, 0xF8);
    for (int i = 0; i < 9 ; i++ ) trackColors << QColor(0x31, 0x8C, 0xE7) ;

    minNote = 21;
    maxNote = 108;
    whiteKeySize = 17;
    blackKeySize = 11;

    songTime = -2; //in sec
    songTimeShowed = 5; //in sec
    selectedTrack = 0;

    isIntervalOn = false;
    intInitTime = -1;
    intFinalTime = -1;
}

//compute drawing parameters for new file then call update which will call paintEvent.
bool DisplayArea::createInitialDisplay(smf::MidiFile *midiFile)
{
    this->midifile = midiFile;

    // compute (once) all parameters that depends only on the midifile
    //find highest and lowest notes of the piano
    //Note careful : works only for single track midi file
    int highestNote = 21; //lowest possible note on a keyboard : C2 = 21 in MIDI
    int lowestNote = 108; //highest possible note on a keyboard : C8 = 108 in MIDI
    for (int i = 0; i < (*midifile).getTrackCount();i++ )
    {
        for (int j = 0; j < (*midifile)[i].getEventCount();j++ )
        {
            if ((*midifile)[i][j].isNoteOn())
            {
                int currNote = (*midifile)[i][j].getP1() + transpose;
                if (currNote > highestNote) highestNote = currNote;
                if (currNote < lowestNote ) lowestNote = currNote;
            }
        }
    }

    //no note in the file : show the whole keyboard
    if (lowestNote > highestNote)
    {
        lowestNote = 21;
        highestNote = 108;
    }

    //minNote and maxNote are defined as the first white keys outside the range of play
    this->minNote = std::max(lowestNote - 1,21);
    if (isBlackKey(this->minNote)) this->minNote -=1;
    this->maxNote = std::min(highestNote +1,108);
    if (isBlackKey(this->maxNote)) this->maxNote +=1;

    this->setOneLoopDisplayParameters();
    this->update(); //update the painting.
    return true;
}

void DisplayArea::setOneLoopDisplayParameters()
{
    //reinitialize things that need to be reinitialized at each loop :
    midiCurrentNotes.clear(); // clear this vector that holds data from the previous midifile

    //Get the notes and keys sizes.
    whiteKeyNumber = 0;
    for (int i = this->minNote; i <= this->maxNote; i++)
    {
        if (!isBlackKey(i)) whiteKeyNumber++;
    }
    int w = this->width();
    whiteKeySize = std::max(w/whiteKeyNumber,1);
    blackKeySize = whiteKeySize * 1.5/2.3; //size ratio from my keyboard

    return;
}

bool DisplayArea::isBlackKey(int keyId)
{
    int id = keyId%12;
    if(id == 10 || id == 1 || id == 3 || id == 6 || id == 8 ) return true;
    return false;
}

//"pressed" is drawn above the key if it is valid
void DisplayArea::paintKey(QPainter *painter, int note, const QColor &pressed, int alpha)
{
    const int top = height() - getPianoHeight() + keyLine;
    const bool black = isBlackKey(note);
    const int length = black ? (height() - top) * 0.65 : height() - top - 2;
    const QRectF key(getNoteX0(note) + (black ? 0 : 0.5), top, getNoteWidth(note) - (black ? 0 : 1), length);
    const double radius = std::min(4., key.width() / 4);

    //the top is hidden under the line
    auto shape = [&](const QRectF &r) { QPainterPath path; path.addRoundedRect(r.adjusted(0, -2 * radius, 0, 0), radius, radius); return path; };
    painter->setClipRect(QRect(0, top, width(), height() - top));
    if (!pressed.isValid())
    {
        if (black)
        {
            painter->fillPath(shape(key), QColor(16, 16, 18));
            const double side = key.width() * 0.16;
            painter->fillPath(shape(key.adjusted(side, 0, -side, -key.height() * 0.08)), QColor(56, 56, 62)); //the light on its top
        }
        else
        {
            QLinearGradient light(0, top, 0, height());
            light.setColorAt(0, QColor(0xD9, 0xD5, 0xCA)); //shadow of the line
            light.setColorAt(0.08, QColor(0xF8, 0xF5, 0xEE));
            light.setColorAt(1, QColor(0xFF, 0xFD, 0xF8));
            painter->fillPath(shape(key), light);
        }
    }
    else
    {
        QColor color = pressed;
        color.setAlpha(alpha);
        painter->fillPath(shape(key), color);
    }
    painter->setClipping(false);
}

void DisplayArea::paintPiano(QPainter *painter)
{
    const int h = height(), w = width(), ph = getPianoHeight(), h0 = h - ph;
    painter->fillRect(0, h0, w, ph, QColor(12, 12, 14));

    for (bool black : {false, true}) //the black keys are above the white ones
    {
        for (int i = minNote; i <= maxNote; i++) if (isBlackKey(i) == black) paintKey(painter, i, QColor(), 255);
        for (const auto &note : midiCurrentNotes) if (isBlackKey(note.first) == black) paintKey(painter, note.first, note.second, 190);
        for (int note : currPressedNotes)
            if (isBlackKey(note) == black) paintKey(painter, note, wrongNotes.count(note) ? wrongNoteColor : getPressedKeyColor(note), 220);
    }

    //name of the C keys, if there is enough room for all of them
    QFont font = painter->font();
    font.setPixelSize(std::clamp(whiteKeySize / 2, 9, 13));
    font.setWeight(QFont::DemiBold);
    painter->setFont(font);
    painter->setPen(QColor(0x7A, 0x6C, 0x50));
    if (QFontMetrics(font).horizontalAdvance("C4") <= whiteKeySize + 2)
        for (int i = minNote; i <= maxNote; i++)
            if (i % 12 == 0)
            {
                QRect text(getNoteX0(i) - 3, h - 24, getNoteWidth(i) + 6, 18);
                text.moveRight(std::min(text.right(), w - 1));
                painter->drawText(text, Qt::AlignCenter, QString("C%1").arg(i / 12 - 1));
            }

    painter->fillRect(0, h0, w, keyLine, Theme::ivory);

    //wrong keys outside of the displayed keyboard : red strip on their side
    if (!wrongNotes.empty())
    {
        const int strip = std::max(8, whiteKeySize/3);
        if (*wrongNotes.begin() < minNote) painter->fillRect(0, h0 + keyLine, strip, ph - keyLine, wrongNoteColor);
        if (*wrongNotes.rbegin() > maxNote) painter->fillRect(w - strip, h0 + keyLine, strip, ph - keyLine, wrongNoteColor);
    }
}

//a vertical line on the left of each C
void DisplayArea::paintOctaves(QPainter *painter)
{
    QColor color = backgroundColor.lightness() > 128 ? Qt::black : Qt::white;
    color.setAlpha(40);
    for (int i = minNote + 1; i <= maxNote; i++)
        if (i % 12 == 0) painter->fillRect(getNoteX0(i), 0, 1, getNoteAreaHeight(), color);
}

//what happens above the keys being played : by the song (the effect stops with it), or by the player in Play mode
void DisplayArea::paintEffects(QPainter *painter)
{
    if (noteEffect == GameOptions::NoEffect) return;
    const double bottom = getNoteAreaHeight();
    painter->save();
    painter->setClipRect(QRectF(0, 0, width(), bottom));
    painter->setPen(Qt::NoPen);
    for (const auto &[note, effect] : noteEffects)
    {
        const QColor color = effect.color;
        const double start = effect.start, elapsed = effect.elapsed;
        const double size = whiteKeySize, x = getNoteX0(note) + getNoteWidth(note) / 2.;
        auto withAlpha = [&](double alpha) { QColor c = color.lighter(120); c.setAlphaF(std::clamp(alpha, 0., 1.)); return c; };
        if (noteEffect == GameOptions::Glow)
        {
            QRadialGradient light(QPointF(x, bottom), size * 2.4);
            light.setColorAt(0, withAlpha(0.8));
            light.setColorAt(1, withAlpha(0));
            painter->fillRect(QRectF(x - size * 2.4, bottom - size * 2.4, size * 4.8, size * 2.4), light);
        }
        if (noteEffect == GameOptions::Beam)
        {
            QLinearGradient light(0, bottom, 0, bottom * 0.45);
            light.setColorAt(0, withAlpha(0.55));
            light.setColorAt(1, withAlpha(0));
            painter->fillRect(QRectF(getNoteX0(note), bottom * 0.45, getNoteWidth(note), bottom * 0.55), light);
        }
        if (noteEffect == GameOptions::Ripple)
        {
            for (double age : {elapsed, elapsed - 0.15})
            {
                if (age < 0 || age > 0.6) continue;
                painter->setPen(QPen(withAlpha(0.9 * (1 - age / 0.6)), 2));
                painter->setBrush(Qt::NoBrush);
                painter->drawEllipse(QPointF(x, bottom), size * (0.5 + 5 * age), size * (0.3 + 3 * age));
            }
            painter->setPen(Qt::NoPen);
        }
        if (noteEffect == GameOptions::Sparks)
        {
            for (int i = 0; i < 10; i++)
            {
                //pseudo random, but always the same for a given note
                const double r1 = std::abs(std::fmod(std::sin(note * 12.9898 + start * 7.13 + i * 78.233) * 43758.5453, 1.));
                const double r2 = std::abs(std::fmod(std::sin(note * 39.3467 + start * 3.71 + i * 11.135) * 24634.6345, 1.));
                const double life = 0.35 + 0.35 * r2, age = elapsed / life;
                if (age < 0 || age > 1) continue;
                const double sx = x + (r1 - 0.5) * size * 5 * age;
                const double sy = bottom - size * (1.5 + 3.5 * r2) * (1.6 * age - age * age);
                painter->setBrush(withAlpha(1 - age));
                const double radius = std::max(1.5, size * 0.11) * (1 - age / 2);
                painter->drawEllipse(QPointF(sx, sy), radius, radius);
            }
        }
    }
    painter->restore();
}

//a line and a number at the beginning of each measure
void DisplayArea::paintMeasures(QPainter *painter)
{
    QColor color = backgroundColor.lightness() > 128 ? Qt::black : Qt::white;
    for (const Measure &measure : *measures)
    {
        if (measure.time < songTime || measure.time > songTime + songTimeShowed) continue;
        const int y = getHeightForTime(measure.time) + visualOffset;
        color.setAlpha(70);
        painter->fillRect(0, y, width(), 1, color);
        color.setAlpha(170);
        painter->setPen(color);
        painter->drawText(4, y - 3, QString::number(measure.number));
    }
}

void DisplayArea::paintNotes(QPainter *painter)
{
    // update the curent keypressed
    midiCurrentNotes.clear();
    noteEffects.clear();
    const bool isPlayMode = gameMode == 2; //there, the keys of the active tracks are lit by the player, not by the song
    if (isPlayMode)
        for (const auto &[note, time] : keyPressTimes)
            if (note >= minNote && note <= maxNote) noteEffects[note] = {getPressedKeyColor(note), time, clock.elapsed() / 1000. - time};

    // paint the keys.
    float maxTime = songTime + songTimeShowed;

    for (int i = 0; i < midifile->getTrackCount(); i++ )
    {
        for (int j = 0; j < (*midifile)[i].getEventCount(); j++ )
        {
            if ((*midifile)[i][j].isNoteOn())
            {
                int currNote = (*midifile)[i][j].getP1() + transpose;
                float startNoteTime = (*midifile)[i][j].seconds;
                float endNoteTime = (*midifile)[i][j].seconds + (*midifile)[i][j].getDurationInSeconds();

                if (startNoteTime > maxTime + 0.05) continue;
                if (endNoteTime < songTime - 0.05 ) continue;

                const QColor trackColor = getTrackColor(i);
                QColor thismidiNoteColor = isBlackKey(currNote) ? trackColor.darker(125) : trackColor;
                const bool isInactive = (selectedTrack != 0 && i != selectedTrack - 1)
                                     || (isIntervalOn && (startNoteTime < intInitTime || startNoteTime > intFinalTime));
                if (isInactive) thismidiNoteColor = Qt::gray;

                //a small space between two notes ; very short notes (trills) stay visible
                const qreal bottom = getHeightForTime(startNoteTime) + visualOffset - 1;
                const qreal top = std::min<qreal>(getHeightForTime(endNoteTime) + visualOffset, bottom - 6);
                const QRectF rect(getNoteX0(currNote) + 0.5, top, getNoteWidth(currNote) - 1, bottom - top);
                const qreal radius = std::min({5., rect.width() / 3, rect.height() / 3});
                painter->setPen(Qt::NoPen);
                painter->setBrush(thismidiNoteColor);
                painter->drawRoundedRect(rect, radius, radius);

                if (startNoteTime < songTime && endNoteTime > songTime )
                {
                    if (!isInactive && !isPlayMode)
                    {
                        midiCurrentNotes[currNote] = trackColor;
                        noteEffects[currNote] = {trackColor, startNoteTime, songTime - startNoteTime};
                    }
                    if (isInactive) midiCurrentNotes.insert({currNote, inactiveKeyColor}); //does not replace an active note
                }
            }
        }
    }
}

QColor DisplayArea::getTrackColor(int track)
{
    return trackColors.at(std::min(track, int(trackColors.size()) - 1)); //the last color is for "track 8 or more"
}

QColor DisplayArea::getPressedKeyColor(int note)
{
    if (!useTrackColorForKeys || !isMidiSelectedFileValid) return keyboardNoteColor;
    if (selectedTrack != 0) return getTrackColor(selectedTrack - 1);

    //all tracks : the one that plays this note the closest to the current time
    int track = -1;
    double closest = 0;
    for (int i = 0; i < midifile->getTrackCount(); i++)
    {
        for (int j = 0; j < (*midifile)[i].getEventCount(); j++)
        {
            const smf::MidiEvent &event = (*midifile)[i][j];
            if (!event.isNoteOn() || event.getP1() + transpose != note) continue;
            const double distance = std::abs(event.seconds - songTime);
            if (track == -1 || distance < closest) { track = i; closest = distance; }
        }
    }
    return track == -1 ? keyboardNoteColor : getTrackColor(track);
}

int DisplayArea::getHeightForTime(float t)
{
    float h = getNoteAreaHeight();
    float timeAtH = songTime;
    float timeAt0 = songTime + songTimeShowed;
    return (timeAt0 - t) * h / (timeAt0 - timeAtH);
}

//number of white keys between the first key of the display and this note
int DisplayArea::whiteKeyIndex(int note)
{
    static const int before[12] = {0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6}; //white keys of the octave before each note
    return (note / 12 - minNote / 12) * 7 + before[note % 12] - before[minNote % 12];
}

//the white keys share the whole width, in whole pixels : some of them are 1 pixel wider than the others
int DisplayArea::whiteKeyEdge(int index)
{
    return std::floor(double(index) * width() / whiteKeyNumber);
}

int DisplayArea::getNoteX0(int note)
{
    const int x = whiteKeyEdge(whiteKeyIndex(note));
    if (!isBlackKey(note)) return x;
    if (note%12 == 8) return x - blackKeySize/2; //centered black key between 2 white
    if (note%12 == 1 || note%12 == 6) return x - blackKeySize*3/4; //black keys more on the left white key
    return x - blackKeySize/4; //black keys more on the right white key
}

int DisplayArea::getNoteWidth(int note)
{
    if (isBlackKey(note)) return blackKeySize;
    return whiteKeyEdge(whiteKeyIndex(note) + 1) - whiteKeyEdge(whiteKeyIndex(note));
}

int DisplayArea::getNoteAreaHeight()
{
    return this->height() - getPianoHeight();
}

int DisplayArea::getPianoHeight()
{
    return std::max(100,this->height()/4);
}

void DisplayArea::paintEvent(QPaintEvent *event)
{
    QPainter painter;
    painter.begin(this);
    painter.setRenderHint(QPainter::Antialiasing);
    //qDebug() << "why does a Qdebug here make it work ???? ";
    painter.fillRect(event->rect(), backgroundColor); //create the uniform colored background
    this->setOneLoopDisplayParameters(); //(mainly) update key sizes depending on window width
    if (isMidiSelectedFileValid && showOctaves) this->paintOctaves(&painter);
    if (isMidiSelectedFileValid && measures) this->paintMeasures(&painter); //behind the notes
    if (isMidiSelectedFileValid) this->paintNotes(&painter); //add all the notes if there are some
    if (isMidiSelectedFileValid) this->paintEffects(&painter);
    this->paintPiano(&painter); //add the keyboard above the notes (to have proper boarders, the notes goes "under" the keyboard)

    painter.end();
}

void DisplayArea::getParamsFromManager(GameManager *manager){
    isMidiSelectedFileValid = manager->isMidiSelectedFileValid;
    songTime = manager->songTime;
    selectedTrack = manager->selectedTrack;
    isIntervalOn = manager->isIntervalOn;
    intInitTime = manager->intInitTime;
    intFinalTime = manager->intFinalTime;
    wrongNotes = manager->wrongNotes;
    currPressedNotes.clear();
    for (int note : manager->currPressedNotes) //a wrong key that is not displayed is shown by paintPiano
        if (!wrongNotes.count(note) || (note >= minNote && note <= maxNote)) currPressedNotes.insert(note);
    for (int note : currPressedNotes) keyPressTimes.insert({note, clock.elapsed() / 1000.}); //keeps the time of those already pressed
    std::erase_if(keyPressTimes, [this](const auto &key) { return !currPressedNotes.count(key.first); });
    gameMode = manager->gameMode;
    transpose = manager->transpose;
    useTrackColorForKeys = manager->options.useTrackColorForKeys;
    showOctaves = manager->options.showOctaves;
    noteEffect = manager->options.noteEffect;
    songTimeShowed = manager->options.visibleTime;
    measures = manager->options.showMeasures ? &manager->measures : nullptr;

    backgroundColor = manager->options.backgroundColor;
    backgroundColor.setAlpha(255); //there is nothing to see behind
    keyboardNoteColor = manager->options.keyboardNoteColor;
    if (manager->options.MIDINoteColors.size() > 0 ) trackColors = manager->options.MIDINoteColors;

    if (manager->isMidiSelectedFileValid) createInitialDisplay(&manager->midifile);
}

void DisplayArea::animate()
{
   update(); //QT created slot that call paintEvent.
}

