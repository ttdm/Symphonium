#include "fretboardview.h"
#include "gamemanager.h"
#include "theme.h"

#include <QCoreApplication>
#include <QPainter>

#include <algorithm>
#include <cmath>

static const qreal namesWidth = 40, openWidth = 56, rightMargin = 14, numbersHeight = 28;
static const qreal horizonWidth = 10; //of the whole lane, with the strongest perspective
static const int minFrets = 5;
static const QColor wood(58, 42, 30), openStrings(31, 31, 33), fretColor(185, 180, 168, 170), markColor(143, 132, 104, 136), textColor(17, 17, 17);

FretboardView::FretboardView(const Instrument &instrument) : instrument(instrument)
{
    for (const Instrument::String &string : instrument.strings) usualTuning.push_back(string.pitch);
    tuning = usualTuning;
}

void FretboardView::paint(QPainter *painter, const QSize &size, const Scene &scene)
{
    this->painter = painter;
    this->scene = &scene;

    readReview(scene);
    findNotePlaces();
    setSizes(size);
    if (scene.hasSong) paintFloor();
    paintNeck();
    if (scene.hasSong) paintNotes();
    if (scene.hasSong) paintExtraNotes();
    paintPressedNotes();
    if (scene.hasSong) paintUnreachableNotes();
}

void FretboardView::findNotePlaces()
{
    if (placedNotes == scene->notes && placedTranspose == scene->transpose && placedTrack == scene->selectedTrack) return;
    placedNotes = scene->notes;
    placedTranspose = scene->transpose;
    placedTrack = scene->selectedTrack;
    Fingering fingering = findFingering(*placedNotes, usualTuning, Instrument::maxFret, placedTranspose, placedTrack - 1);
    tuning = std::move(fingering.tuning);
    places = std::move(fingering.places);

    unreachable = 0;
    int lowest = Instrument::maxFret, highest = 0;
    for (size_t i = 0; i < places.size(); i++)
    {
        if (!scene->isSelected((*placedNotes)[i])) continue;
        if ((*placedNotes)[i].isPercussion()) continue;
        if (!places[i].isValid()) unreachable++;
        else if (places[i].fret > 0)
        {
            lowest = std::min(lowest, places[i].fret);
            highest = std::max(highest, places[i].fret);
        }
    }
    if (highest == 0) { songFirstFret = 1; songLastFret = Instrument::maxFret; return; }

    songFirstFret = std::max(1, lowest - 1);
    songLastFret = std::min(Instrument::maxFret, std::max(highest + 1, songFirstFret + minFrets - 1));
    songFirstFret = std::min(songFirstFret, songLastFret - minFrets + 1);
}

void FretboardView::setSizes(const QSize &size)
{
    width = size.width();
    height = size.height();
    firstFret = scene->onlySongFrets ? songFirstFret : 1;
    lastFret = scene->onlySongFrets ? songLastFret : Instrument::maxFret;

    left = namesWidth + openWidth;
    right = std::max(left + 1, width - rightMargin);
    fretWidth = (right - left) / (lastFret - firstFret + 1);
    neckHeight = std::max(90., height / (scene->review ? 3. : scene->neck.neckPart)); //in a review, the place is small and the notes have numbers
    top = height - neckHeight - numbersHeight;
    stringGap = neckHeight / tuning.size();
}

// ---- Perspective ----

//the notes accelerate like on a road: slow at the horizon, fast when they arrive
double FretboardView::wayAt(double delay) const
{
    const double part = std::max(0., delay) / scene->visibleTime, depth = scene->neck.acceleration * 0.078;
    if (depth == 0) return part;
    return (1 - 1 / (1 + depth * part)) / (1 - 1 / (1 + depth));
}

qreal FretboardView::scaleAt(double delay) const
{
    //in a review, the notes that are far have to be readable
    const qreal far = std::max({horizonWidth / (right - left), 1 - scene->neck.perspective / 100., scene->review ? 0.35 : 0.});
    return 1 - (1 - std::min(1., far)) * wayAt(delay);
}

QPointF FretboardView::project(const QPointF &onNeck, double delay) const
{
    const double way = wayAt(delay), scale = scaleAt(delay);
    const qreal middle = width / 2, bottom = top + neckHeight;
    return QPointF(middle + (onNeck.x() - middle) * scale,
                   bottom - way * height * 0.68 - (bottom - onNeck.y()) * (scene->neck.squeezedHeight && !scene->review ? scale : 1 - 0.6 * way));
}

qreal FretboardView::stringY(int string) const
{
    return top + ((scene->neck.lowestOnTop ? string : int(tuning.size()) - 1 - string) + 0.5) * stringGap;
}

QRectF FretboardView::noteRect(const Place &place) const
{
    const qreal y = stringY(place.string);
    if (place.fret == 0) return QRectF(namesWidth, y - stringGap * 0.18, right - namesWidth, stringGap * 0.36);
    const qreal noteWidth = std::min(fretWidth * 0.86, 150.), noteHeight = stringGap * 0.72;
    return QRectF(fretLeft(place.fret) + (fretWidth - noteWidth) / 2, y - noteHeight / 2, noteWidth, noteHeight);
}

// ---- Drawing ----

//in a review, only the results have a color: late and early would look like two of the strings
QColor FretboardView::stringColor(int string) const
{
    return scene->review ? QColor(150, 148, 142) : instrument.strings[string].color;
}

void FretboardView::paintText(const QPointF &center, const QString &text, qreal size, const QColor &color)
{
    QFont font = painter->font();
    font.setPixelSize(std::max(1, qRound(size)));
    font.setWeight(QFont::DemiBold);
    painter->setFont(font);
    painter->setPen(color);
    painter->drawText(QRectF(center.x() - 400, center.y() - 50, 800, 100), Qt::AlignCenter, text);
}

//one strip for each fret, one line for each beat
void FretboardView::paintFloor()
{
    const qreal bottom = top + neckHeight;
    painter->setPen(QPen(scene->lineColor(34), 1));
    for (int fret = firstFret; fret <= lastFret + 1; fret++)
        painter->drawLine(project({fretLeft(fret), bottom}, 0), project({fretLeft(fret), bottom}, scene->visibleTime));

    if (!scene->measures) return;
    const std::vector<Measure> &measures = *scene->measures;
    const auto paintLine = [&](double time, int alpha, qreal line) {
        const double delay = time - scene->time;
        if (delay < 0 || delay > scene->visibleTime) return false;
        painter->setPen(QPen(scene->lineColor(alpha), line));
        painter->drawLine(project({left, bottom}, delay), project({right, bottom}, delay));
        return true;
    };
    for (size_t i = 0; i < measures.size(); i++)
    {
        if (i + 1 < measures.size())
            for (int beat = 1; beat < measures[i].beats; beat++)
                paintLine(measures[i].time + (measures[i + 1].time - measures[i].time) * beat / measures[i].beats, 34, 1);
        if (!paintLine(measures[i].time, 100, 2)) continue;
        const QPointF side = project({left, bottom}, measures[i].time - scene->time) - QPointF(16, 0);
        if (side.y() < top - 8) //it would touch the names of the strings
            paintText(side, QString::number(measures[i].number), 13, scene->lineColor(170));
    }
}

void FretboardView::paintNeck()
{
    const qreal numbersY = top + neckHeight + numbersHeight / 2;

    painter->setOpacity(0.6); //the floor is visible behind
    painter->fillRect(QRectF(left, top, right - left, neckHeight), wood);
    painter->fillRect(QRectF(namesWidth, top, openWidth, neckHeight), openStrings);
    painter->setOpacity(1);

    for (int fret = firstFret; fret <= lastFret; fret++)
    {
        const qreal x = fretLeft(fret) + fretWidth / 2;
        painter->setPen(Qt::NoPen);
        painter->setBrush(markColor);
        if (fret == 12) for (qreal y : {0.25, 0.75}) painter->drawEllipse(QPointF(x, top + neckHeight * y), 5, 5);
        else if (fret < 12 ? fret >= 3 && fret % 2 == 1 && fret != 11 : fret >= 15 && fret % 2 == 1)
            painter->drawEllipse(QPointF(x, top + neckHeight / 2), 5, 5);
        paintText({x, numbersY}, QString::number(fret), std::clamp(fretWidth * 0.4, 9., 15.), scene->lineColor(190));
    }
    paintText({namesWidth + openWidth / 2, numbersY}, "0", 15, scene->lineColor(190));
    for (int fret = firstFret; fret <= lastFret + 1; fret++)
    {
        const bool isNut = fret == 1;
        painter->fillRect(QRectF(fretLeft(fret) - (isNut ? 4 : 1), top, isNut ? 6 : 2, neckHeight), isNut ? Theme::ivory : fretColor);
    }
    for (int i = 0; i < instrument.strings.size(); i++)
    {
        const qreal thickness = 5 - i * 3. / instrument.strings.size();
        painter->fillRect(QRectF(namesWidth, stringY(i) - thickness / 2, right - namesWidth, thickness), stringColor(i));
        paintText({namesWidth / 2, stringY(i)}, noteName(tuning[i]), 17, stringColor(i));
    }
}

void FretboardView::paintNotes()
{
    //the notes of the other tracks are not for this instrument
    std::vector<size_t> visible;
    double next = scene->time + scene->visibleTime;
    for (size_t i = 0; i < places.size(); i++)
    {
        const SongNote &note = (*scene->notes)[i];
        if (!places[i].isValid() || !scene->isSelected(note)) continue;
        if (note.end <= scene->time || note.start >= scene->time + scene->visibleTime) continue;
        visible.push_back(i);
        if (note.start > scene->time && scene->isInLoop(note)) next = std::min(next, note.start);
    }
    std::stable_sort(visible.begin(), visible.end(), [this](size_t a, size_t b) { return (*scene->notes)[a].start > (*scene->notes)[b].start; }); //the closest above

    if (scene->neck.shadows > 0 && !scene->review)
        for (size_t i : visible) if (scene->isInLoop((*scene->notes)[i])) paintShadow((*scene->notes)[i], places[i]);
    for (size_t i : visible)
    {
        const SongNote &note = (*scene->notes)[i];
        if (!scene->isInLoop(note)) continue;
        const double closeness = 1 - (note.start - scene->time) / (scene->visibleTime * 0.4);
        const bool isNext = note.start <= next + 0.001;
        if (closeness > 0 || isNext) paintFrame(places[i], stringColor(places[i].string), isNext ? 1 : 0.6 * std::min(1., closeness), isNext ? 4 : 2);
    }
    for (size_t i : visible) paintNote((*scene->notes)[i], places[i], resultOf(i));
    if (scene->neck.closingFrame && !scene->review)
        for (size_t i : visible) if (scene->isInLoop((*scene->notes)[i])) paintClosingFrame((*scene->notes)[i], places[i], (*scene->notes)[i].start <= next + 0.001);
}

//on the floor: its front edge crosses the lines of the beats, so the note can be placed in the measure
void FretboardView::paintShadow(const SongNote &note, const Place &place)
{
    const QColor color = stringColor(place.string);
    const QRectF target = noteRect(place);
    const qreal bottom = top + neckHeight, strength = scene->neck.shadows / 100.;
    const double delay = std::max(0., note.start - scene->time), endDelay = std::min(scene->visibleTime, note.end - scene->time);
    const QPointF left(target.left() + target.width() * 0.1, bottom), right(target.right() - target.width() * 0.1, bottom);
    const qreal opacity = std::min(1., (scene->visibleTime - delay) / (scene->visibleTime * 0.25)) * (1 - 0.6 * delay / scene->visibleTime); //discreet far away

    painter->setOpacity(opacity * strength * 0.55);
    painter->setPen(Qt::NoPen);
    painter->setBrush(color);
    painter->drawPolygon(QPolygonF({project(left, delay), project(right, delay), project(right, endDelay), project(left, endDelay)}));
    if (delay > 0)
    {
        painter->setOpacity(opacity * std::min(1., strength * 1.6));
        painter->setPen(QPen(color, 1 + 2 * strength));
        painter->drawLine(project(left, delay), project(right, delay));
        painter->setPen(QPen(color, 1 + strength));
        const qreal middle = target.center().x();
        for (qreal x : place.fret > 0 ? std::vector<qreal>{middle} : std::vector<qreal>{left.x(), right.x()})
            painter->drawLine(project({x, target.center().y()}, delay), project({x, bottom}, delay));
    }
    painter->setOpacity(1);
}

//during the last beat, at a constant speed: it touches the frame of the note when it has to be played
void FretboardView::paintClosingFrame(const SongNote &note, const Place &place, bool isNext)
{
    const double part = (note.start - scene->time) / scene->beat;
    if (part <= 0 || part > 1) return;
    const qreal margin = 4 + 10 * part;
    painter->setOpacity(std::min(1., (1 - part) * 5) * (isNext ? 1 : 0.35));
    painter->setPen(QPen(Theme::ivory, 3));
    painter->setBrush(Qt::NoBrush);
    painter->drawRoundedRect(noteRect(place).adjusted(-margin, -margin, margin, margin), 9 + margin, 9 + margin);
    painter->setOpacity(1);
}

//where a note will arrive
void FretboardView::paintFrame(const Place &place, const QColor &color, qreal opacity, qreal line)
{
    painter->setOpacity(opacity);
    painter->setPen(QPen(color, line));
    painter->setBrush(Qt::NoBrush);
    painter->drawRoundedRect(noteRect(place), 9, 9);
    painter->setOpacity(1);
}

void FretboardView::paintNote(const SongNote &note, const Place &place, const NoteResult *result)
{
    const bool isOpen = place.fret == 0, isInactive = !result && !scene->isInLoop(note);
    const QColor color = isInactive ? QColor(Qt::gray) : stringColor(place.string);
    const double delay = std::max(0., note.start - scene->time);
    const double endDelay = std::min(scene->visibleTime, note.end - scene->time);
    const qreal scale = scaleAt(delay);
    const qreal opacity = std::min(1., (scene->visibleTime - delay) / (scene->visibleTime * 0.25)) * (isInactive ? 0.5 : 1); //appears at the horizon

    const QRectF target = noteRect(place);
    const QPointF center = project(target.center(), delay);
    QRectF rect(0, 0, target.width() * scale, target.height() * scale);
    rect.moveCenter(center);

    //the way to the string
    if (result && !isOpen)
    {
        painter->setOpacity(opacity * 0.55);
        painter->setPen(QPen(color, 2));
        painter->drawLine(center, target.center());
    }
    //the duration
    const qreal inside = target.width() * 0.07;
    const QPointF begin(target.left() + inside, target.center().y()), end(target.right() - inside, target.center().y());
    painter->setOpacity(opacity * (isOpen ? 0.15 : 0.35));
    painter->setPen(Qt::NoPen);
    painter->setBrush(color);
    painter->drawPolygon(QPolygonF({project(begin, delay), project(end, delay), project(end, endDelay), project(begin, endDelay)}));

    const PlayedNote *played = result ? playedNote(*result) : nullptr;

    const bool isPlayed = delay == 0 && !isInactive && !scene->isPlayMode;
    QColor fill = result ? colorOf(*result) : color, outline = isOpen ? fill : textColor, text = isOpen ? Theme::ivory : textColor;
    if (isOpen) fill.setAlpha(130);
    const bool isFilled = !result || result->kind == NoteKind::Correct;
    if (!isFilled)
    {
        outline = colorOf(*result);
        text = outline.lighter(140);
        fill = result->kind == NoteKind::Missed ? QColor(27, 27, 30, 170) : outline.darker(300);
        if (isOpen) fill.setAlpha(130);
    }
    painter->setOpacity(opacity);
    painter->setPen(isPlayed && isFilled ? QPen(Theme::ivory, 4) : QPen(outline, isFilled ? 1.5 : 3, result && result->kind == NoteKind::Missed ? Qt::DashLine : Qt::SolidLine));
    painter->setBrush(fill);
    painter->drawRoundedRect(rect, 9 * scale, 9 * scale);
    if (result) addSpot(result, rect);

    const qreal textSize = std::min({30., target.height() * (isOpen ? 0.9 : 0.62), fretWidth * 0.5}) * scale;
    //what was found, next to the number: the difference, or the note that was played instead
    QString found = result ? differenceText(*result) : QString();
    if (result && result->kind == NoteKind::Uncertain) found = "?";
    if (result && result->kind == NoteKind::WrongPitch && played) found = noteName(played->pitch);
    const qreal foundSize = std::max(textSize * 0.6, std::min(textSize, 9.)), shift = found.isEmpty() ? 0 : std::min(rect.width() * 0.2, textSize * 1.4);
    if (textSize >= 7) paintText(center - QPointF(shift, 0), QString::number(place.fret), textSize * (found.isEmpty() ? 1 : 0.85), text);
    if (textSize >= 7 && !found.isEmpty()) paintText(center + QPointF(shift, 0), found, foundSize, text);
    if (result && result->kind == NoteKind::WrongPitch) paintCross(painter, rect.topRight() + QPointF(-4, 4) * scale, 7 * scale);
    painter->setOpacity(1);
}

//played, but not in the song. Nobody knows on which string: only its time and its name are shown, across the whole floor
void FretboardView::paintExtraNotes()
{
    static const double sameTime = 0.03;
    const std::vector<const NoteResult *> &extras = extraNotes();
    for (size_t i = 0; i < extras.size();)
    {
        const double time = playedNote(*extras[i])->time, delay = time - scene->time;
        QStringList names;
        const size_t first = i;
        for (; i < extras.size() && std::abs(playedNote(*extras[i])->time - time) <= sameTime; i++) names << noteName(playedNote(*extras[i])->pitch);
        if (delay < 0 || delay > scene->visibleTime) continue;

        const qreal scale = scaleAt(delay), bottom = top + neckHeight;
        const QPointF end = project({right, bottom}, delay);
        painter->setPen(QPen(reviewColors.mistake, 2, Qt::DotLine));
        painter->drawLine(project({left, bottom}, delay), end);
        const qreal size = std::max(11., 20 * scale);
        QFont font = painter->font();
        font.setPixelSize(qRound(size));
        font.setWeight(QFont::DemiBold);
        const qreal textWidth = QFontMetricsF(font).horizontalAdvance(names.join(" "));
        const QPointF cross(std::min(end.x() + size, width - textWidth - size * 1.5), end.y() - size * 0.8);
        paintCross(painter, cross, size * 0.35);
        for (size_t j = first; j < i; j++) addSpot(extras[j], QRectF(cross.x() + size * (j == first ? -0.5 : 0.8) + textWidth * (j - first) / (i - first), cross.y() - size / 2, textWidth / (i - first) + (j == first ? size * 1.3 : 0), size));
        paintText(cross + QPointF(size * 0.8 + textWidth / 2, 0), names.join(" "), size, reviewColors.mistake.lighter(140));
    }
}

//the sound does not tell on which string a note was played: the expected place, or else the closest one
void FretboardView::paintPressedNotes()
{
    if (scene->pressedNotes.empty()) return;

    std::map<int, Place> expected; //by pitch
    Place hand;
    double closest = -1;
    for (size_t i = 0; scene->hasSong && i < places.size(); i++)
    {
        const SongNote &note = (*scene->notes)[i];
        if (!places[i].isValid() || !scene->isSelected(note)) continue;
        if (note.end > scene->time - 0.1 && note.start < scene->time + 0.5) expected.insert({note.transposed(scene->transpose), places[i]});
        const double distance = std::abs(note.start - scene->time);
        if (closest < 0 || distance < closest) { closest = distance; hand = places[i]; }
    }

    for (int pitch : scene->pressedNotes)
    {
        const auto found = expected.find(pitch);
        const Place place = found != expected.end() ? found->second : closestPlace(pitch, tuning, Instrument::maxFret, hand);
        if (!place.isValid()) continue;
        QRectF rect = noteRect(place);
        if (place.fret > 0) rect &= QRectF(left, top, right - left, neckHeight); //it may be on a fret that is not displayed
        if (rect.isEmpty()) //then it is on the side
        {
            const qreal side = std::max(8., fretWidth / 6);
            rect = QRectF(place.fret < firstFret ? left : right - side, stringY(place.string) - stringGap * 0.36, side, stringGap * 0.72);
        }
        const bool isWrong = scene->wrongNotes.count(pitch);
        painter->setPen(QPen(Theme::ivory, 4));
        painter->setBrush(isWrong ? wrongNoteColor : scene->pressedColor);
        painter->drawRoundedRect(rect, 9, 9);
        if (rect.width() > 20) paintText(rect.center(), QString::number(place.fret), std::min({30., rect.height() * 0.62, fretWidth * 0.5}), Theme::ivory);
    }
}

void FretboardView::paintUnreachableNotes()
{
    if (unreachable == 0) return;
    //: %1 is a number
    const QString text = QCoreApplication::translate("FretboardView", "Notes that this instrument cannot play: %1").arg(unreachable);
    paintText({width / 2, 20}, text, 14, scene->lineColor(190));
}
