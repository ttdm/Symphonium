#include "pianoview.h"
#include "gamemanager.h"
#include "theme.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

static const int visualOffset = -2; // With a visual small offset, the sound and the visual seems to be better synchronized.
static const QColor inactiveKeyColor(130, 130, 130);
static const int keyLine = 2; //height of the line above the piano

void PianoView::paint(QPainter *painter, const QSize &size, const Scene &scene)
{
    this->painter = painter;
    this->scene = &scene;
    width = size.width();
    height = size.height();

    readReview(scene);
    findRange();
    setKeySizes();
    playedNotes.clear();
    if (scene.hasSong)
    {
        if (scene.showOctaves) paintOctaves();
        if (scene.measures) paintMeasures(); //behind the notes
        paintNotes();
        if (scene.review) paintReviewMarks(); //above all the notes
    }
    paintPiano(); //above the notes, that go "under" it
}

//the first white keys outside of the notes of the song
void PianoView::findRange()
{
    if (rangeNotes == scene->notes && rangeTranspose == scene->transpose) return;
    rangeNotes = scene->notes;
    rangeTranspose = scene->transpose;

    int highest = 21, lowest = 108; //limits of a real piano
    for (const SongNote &note : *scene->notes)
    {
        highest = std::max(highest, note.transposed(scene->transpose));
        lowest = std::min(lowest, note.transposed(scene->transpose));
    }
    if (lowest > highest) { lowest = 21; highest = 108; } //no note : the whole keyboard

    minNote = std::max(lowest - 1, 21);
    if (isBlackKey(minNote)) minNote--;
    maxNote = std::min(highest + 1, 108);
    if (isBlackKey(maxNote)) maxNote++;
}

void PianoView::setKeySizes()
{
    whiteKeyNumber = 0;
    for (int i = minNote; i <= maxNote; i++) if (!isBlackKey(i)) whiteKeyNumber++;
    whiteKeySize = std::max(width/whiteKeyNumber, 1);
    blackKeySize = whiteKeySize * 1.5/2.3; //size ratio from my keyboard
}

bool PianoView::isBlackKey(int note)
{
    const int id = note%12;
    return id == 10 || id == 1 || id == 3 || id == 6 || id == 8;
}

//"pressed" is drawn above the key if it is valid
void PianoView::paintKey(int note, const QColor &pressed, int alpha)
{
    const int top = height - pianoHeight() + keyLine;
    const bool black = isBlackKey(note);
    const int length = black ? (height - top) * 0.65 : height - top - 2;
    const QRectF key(noteLeft(note) + (black ? 0 : 0.5), top, noteWidth(note) - (black ? 0 : 1), length);
    const double radius = std::min(4., key.width() / 4);

    //the top is hidden under the line
    auto shape = [&](const QRectF &r) { QPainterPath path; path.addRoundedRect(r.adjusted(0, -2 * radius, 0, 0), radius, radius); return path; };
    painter->setClipRect(QRect(0, top, width, height - top));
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
            QLinearGradient light(0, top, 0, height);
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

void PianoView::paintPiano()
{
    const int h = height, w = width, ph = pianoHeight(), h0 = h - ph;
    painter->fillRect(0, h0, w, ph, QColor(12, 12, 14));

    for (bool black : {false, true}) //the black keys are above the white ones
    {
        for (int i = minNote; i <= maxNote; i++) if (isBlackKey(i) == black) paintKey(i, QColor(), 255);
        for (const auto &note : playedNotes) if (isBlackKey(note.first) == black) paintKey(note.first, note.second, 190);
        for (int note : scene->pressedNotes)
        {
            const bool isWrong = scene->wrongNotes.count(note);
            if (isWrong && (note < minNote || note > maxNote)) continue; //shown below, on the side
            if (isBlackKey(note) == black) paintKey(note, isWrong ? wrongNoteColor : pressedKeyColor(note), 220);
        }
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
                QRect text(noteLeft(i) - 3, h - 24, noteWidth(i) + 6, 18);
                text.moveRight(std::min(text.right(), w - 1));
                painter->drawText(text, Qt::AlignCenter, QString("C%1").arg(i / 12 - 1));
            }

    painter->fillRect(0, h0, w, keyLine, Theme::ivory);

    //wrong keys outside of the displayed keyboard : red strip on their side
    const std::set<int> &wrongNotes = scene->wrongNotes;
    if (!wrongNotes.empty())
    {
        const int strip = std::max(8, whiteKeySize/3);
        if (*wrongNotes.begin() < minNote) painter->fillRect(0, h0 + keyLine, strip, ph - keyLine, wrongNoteColor);
        if (*wrongNotes.rbegin() > maxNote) painter->fillRect(w - strip, h0 + keyLine, strip, ph - keyLine, wrongNoteColor);
    }
}

//a vertical line on the left of each C
void PianoView::paintOctaves()
{
    const QColor color = scene->lineColor(40);
    for (int i = minNote + 1; i <= maxNote; i++)
        if (i % 12 == 0) painter->fillRect(noteLeft(i), 0, 1, noteAreaHeight(), color);
}

//a line and a number at the beginning of each measure
void PianoView::paintMeasures()
{
    for (const Measure &measure : *scene->measures)
    {
        if (measure.time < scene->time || measure.time > scene->time + scene->visibleTime) continue;
        const int y = timeToY(measure.time) + visualOffset;
        painter->fillRect(0, y, width, 1, scene->lineColor(70));
        painter->setPen(scene->lineColor(170));
        painter->drawText(4, y - 3, QString::number(measure.number));
    }
}

void PianoView::paintNotes()
{
    const float maxTime = scene->time + scene->visibleTime;
    for (size_t i = 0; i < scene->notes->size(); i++)
    {
        const SongNote &note = (*scene->notes)[i];
        const float start = note.start, end = note.end;
        if (start > maxTime + 0.05) continue;
        if (end < scene->time - 0.05) continue;

        const int key = note.transposed(scene->transpose);
        if (key < 0 || key > 127) continue; //does not exist once transposed
        const QColor trackColor = scene->trackColor(note.track);
        const bool isInactive = !scene->isSelected(note) || !scene->isInLoop(note);

        //a small space between two notes ; very short notes (trills) stay visible
        const qreal bottom = timeToY(start) + visualOffset - 1;
        const qreal top = std::min<qreal>(timeToY(end) + visualOffset, bottom - 6);
        const QRectF rect(noteLeft(key) + 0.5, top, noteWidth(key) - 1, bottom - top);
        const qreal radius = std::min({5., rect.width() / 3, rect.height() / 3});
        if (const NoteResult *result = resultOf(i))
        {
            painter->setOpacity(scene->isSelected(note) ? 1 : 0.18);
            paintReviewedNote(*result, rect, radius);
            const QRectF visible = rect & QRectF(0, 0, width, timeToY(scene->time)); //the keys are above the notes
            if (scene->isSelected(note) && !visible.isEmpty()) addSpot(result, visible);
            painter->setOpacity(1);
            if (start < scene->time && end > scene->time && scene->isSelected(note)) playedNotes[key] = colorOf(*result);
            continue;
        }
        painter->setPen(Qt::NoPen);
        painter->setBrush(isInactive ? QColor(Qt::gray) : isBlackKey(key) ? trackColor.darker(125) : trackColor);
        painter->drawRoundedRect(rect, radius, radius);

        if (start < scene->time && end > scene->time)
        {
            if (!isInactive && !scene->isPlayMode) playedNotes[key] = trackColor;
            if (isInactive) playedNotes.insert({key, inactiveKeyColor}); //does not replace an active note
        }
    }
}

void PianoView::paintReviewedNote(const NoteResult &result, const QRectF &rect, qreal radius)
{
    const QColor color = colorOf(result);
    QColor fill = color;
    if (result.kind == NoteKind::WrongPitch || result.kind == NoteKind::Uncertain) fill.setAlpha(85);
    if (result.kind == NoteKind::Missed) fill = Qt::transparent;
    painter->setBrush(fill);
    if (result.kind == NoteKind::Correct) painter->setPen(Qt::NoPen);
    else painter->setPen(QPen(color, 1.6, result.kind == NoteKind::Missed ? Qt::DashLine : Qt::SolidLine));
    painter->drawRoundedRect(result.kind == NoteKind::Correct ? rect : rect.adjusted(0.8, 0.8, -0.8, -0.8), radius, radius);
}

//when and where the player really played
void PianoView::paintReviewMarks()
{
    const auto isVisible = [this](double time) { return time >= scene->time - 0.05 && time <= scene->time + scene->visibleTime + 0.05; };
    std::vector<QPointF> labels;
    const auto paintLabel = [&](const QPointF &at, const QString &text, const QColor &color) {
        for (const QPointF &label : labels) if (std::abs(label.x() - at.x()) < 34 && std::abs(label.y() - at.y()) < 12) return;
        labels.push_back(at);
        painter->setPen(color);
        painter->drawText(at, text);
    };
    QFont font = painter->font();
    font.setPixelSize(12);
    painter->setFont(font);

    for (size_t i = 0; i < scene->notes->size(); i++)
    {
        const NoteResult *result = resultOf(i);
        if (!result) continue;
        const SongNote &note = (*scene->notes)[i];
        const int key = note.transposed(scene->transpose);
        if (key < 0 || key > 127 || !isVisible(note.start) || !scene->isSelected(note)) continue;
        const qreal x = noteLeft(key), w = noteWidth(key), y = timeToY(note.start) + visualOffset - 1;

        if (const PlayedNote *played = playedNote(*result))
        {
            const qreal playedY = timeToY(played->time) + visualOffset - 1;
            if (isLate(*result))
            {
                painter->fillRect(QRectF(x - 1, playedY - 2.5, w + 2, 5), QColor(27, 27, 30));
                painter->fillRect(QRectF(x - 1, playedY - 1, w + 2, 2), Qt::white);
            }
            if (result->kind == NoteKind::WrongPitch)
            {
                const QPointF cross(playedX(played->pitch), playedY);
                painter->setPen(QPen(reviewColors.mistake, 1.5));
                painter->drawLine(QPointF(x + w / 2, y), cross);
                paintCross(painter, cross, 5);
            }
        }
        if (w < 14) continue; //too many labels
        const QString text = result->kind == NoteKind::Uncertain ? "?" : differenceText(*result);
        if (!text.isEmpty()) paintLabel({x + w + 4, y}, text, scene->lineColor(200));
    }
    for (const NoteResult *extra : extraNotes())
    {
        const PlayedNote *played = playedNote(*extra);
        if (!isVisible(played->time)) continue;
        const QPointF center(playedX(played->pitch), timeToY(played->time) + visualOffset - 1);
        paintCross(painter, center, 5);
        addSpot(extra, center, 7);
    }
}

qreal PianoView::playedX(int pitch) const
{
    if (pitch < minNote) return 8;
    if (pitch > maxNote) return width - 8;
    return noteLeft(pitch) + noteWidth(pitch) / 2.;
}

QColor PianoView::pressedKeyColor(int key) const
{
    if (!scene->useTrackColorForKeys || !scene->hasSong) return scene->pressedColor;
    if (scene->selectedTrack != 0) return scene->trackColor(scene->selectedTrack - 1);

    //all tracks : the one that plays this note the closest to the current time
    const SongNote *closest = nullptr;
    for (const SongNote &note : *scene->notes)
    {
        if (note.transposed(scene->transpose) != key) continue;
        if (!closest || std::abs(note.start - scene->time) < std::abs(closest->start - scene->time)) closest = &note;
    }
    return closest ? scene->trackColor(closest->track) : scene->pressedColor;
}

int PianoView::timeToY(float t) const
{
    float h = noteAreaHeight();
    float timeAtH = scene->time;
    float timeAt0 = scene->time + scene->visibleTime;
    return (timeAt0 - t) * h / (timeAt0 - timeAtH);
}

//number of white keys between the first key of the display and this note
int PianoView::whiteKeyIndex(int note) const
{
    static const int before[12] = {0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6}; //white keys of the octave before each note
    return (note / 12 - minNote / 12) * 7 + before[note % 12] - before[minNote % 12];
}

//the white keys share the whole width, in whole pixels : some of them are 1 pixel wider than the others
int PianoView::whiteKeyEdge(int index) const
{
    return std::floor(double(index) * width / whiteKeyNumber);
}

int PianoView::noteLeft(int note) const
{
    const int x = whiteKeyEdge(whiteKeyIndex(note));
    if (!isBlackKey(note)) return x;
    if (note%12 == 8) return x - blackKeySize/2; //centered black key between 2 white
    if (note%12 == 1 || note%12 == 6) return x - blackKeySize*3/4; //black keys more on the left white key
    return x - blackKeySize/4; //black keys more on the right white key
}

int PianoView::noteWidth(int note) const
{
    if (isBlackKey(note)) return blackKeySize;
    return whiteKeyEdge(whiteKeyIndex(note) + 1) - whiteKeyEdge(whiteKeyIndex(note));
}

int PianoView::pianoHeight() const
{
    return std::max(100,height/4);
}
