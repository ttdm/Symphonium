#include "displayarea.h"
#include "fretboardview.h"
#include "gamemanager.h"
#include "instrument.h"
#include "pianoview.h"

#include <QPainter>
#include <QPaintEvent>

#include <algorithm>

static std::unique_ptr<InstrumentView> createView(const Instrument &instrument)
{
    if (instrument.hasStrings()) return std::make_unique<FretboardView>(instrument);
    return std::make_unique<PianoView>();
}

DisplayArea::DisplayArea(QWidget *parent) : QWidget(parent), view(std::make_unique<PianoView>())
{
    setAttribute(Qt::WA_StaticContents);
    const GameOptions defaults;
    scene.backgroundColor = defaults.backgroundColor;
    scene.pressedColor = defaults.keyboardNoteColor;
    scene.trackColors = defaults.MIDINoteColors;
}

static double beatAt(const std::vector<Measure> &measures, double time)
{
    for (size_t i = 1; i < measures.size(); i++)
        if (time < measures[i].time || i + 1 == measures.size())
            return std::clamp((measures[i].time - measures[i - 1].time) / std::max(1, measures[i - 1].beats), 0.2, 2.);
    return 0.6;
}

void DisplayArea::getParamsFromManager(GameManager *manager)
{
    const GameOptions &options = manager->options;

    if (instrument != options.instrument)
    {
        instrument = options.instrument;
        view = createView(Instrument::find(instrument));
    }

    scene.hasSong = manager->isMidiSelectedFileValid;
    scene.notes = manager->songNotes;
    scene.review = manager->review;
    scene.time = manager->songTime;
    scene.visibleTime = options.visibleTime;
    scene.transpose = manager->shownTranspose();
    scene.selectedTrack = manager->shownTrack();
    scene.isLevelReview = manager->isLevelReview;
    scene.isPlayMode = manager->gameMode == 2;

    scene.isLoopOn = manager->isIntervalOn;
    scene.loopBegin = manager->intInitTime;
    scene.loopEnd = manager->intFinalTime;

    scene.pressedNotes = manager->currPressedNotes;
    scene.wrongNotes = manager->wrongNotes;

    scene.measures = options.showMeasures ? &manager->measures : nullptr;
    scene.showOctaves = options.showOctaves;
    scene.onlySongFrets = options.onlySongFrets;
    scene.neck = options.neck;
    scene.beat = beatAt(manager->measures, scene.time);
    scene.backgroundColor = options.backgroundColor;
    scene.backgroundColor.setAlpha(255); //there is nothing to see behind
    scene.pressedColor = options.keyboardNoteColor;
    if (!options.MIDINoteColors.isEmpty()) scene.trackColors = options.MIDINoteColors;
    scene.useTrackColorForKeys = options.useTrackColorForKeys;
}

void DisplayArea::showPassage(double time, const std::vector<Measure> &measures, const SharedNotes &example)
{
    scene.hasSong = true;
    scene.review = nullptr;
    scene.isPlayMode = scene.isLoopOn = false;
    scene.time = time;
    scene.beat = beatAt(measures, time);
    if (!example) return;
    scene.notes = example;
    scene.transpose = scene.selectedTrack = 0;
    if (scene.measures) scene.measures = &measures;
}

void DisplayArea::paintEvent(QPaintEvent *event)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(event->rect(), scene.backgroundColor);
    view->paint(&painter, size(), scene);

    const QRectF note = highlighted ? view->spotOf(highlighted) : QRectF();
    if (note.isNull()) return;
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(Qt::white, 2));
    painter.drawRoundedRect(note, 5, 5);
}

const NoteResult *DisplayArea::resultAt(const QPointF &position) const { return view->resultAt(position); }

void DisplayArea::setHighlighted(const NoteResult *result)
{
    highlighted = result;
    update();
}
