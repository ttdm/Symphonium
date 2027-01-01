#include "displayarea.h"
#include "fretboardview.h"
#include "gamemanager.h"
#include "instrument.h"
#include "pianoview.h"

#include <QPainter>
#include <QPaintEvent>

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
    scene.backgroundColor = options.backgroundColor;
    scene.backgroundColor.setAlpha(255); //there is nothing to see behind
    scene.pressedColor = options.keyboardNoteColor;
    if (!options.MIDINoteColors.isEmpty()) scene.trackColors = options.MIDINoteColors;
    scene.useTrackColorForKeys = options.useTrackColorForKeys;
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
