// The widget where the notes are drawn. It reads the state of the game, and the view of the instrument does the drawing.

#ifndef DISPLAYAREA_H
#define DISPLAYAREA_H

#include <QString>
#include <QWidget>

#include <memory>

#include "instrumentview.h"

class GameManager;

class DisplayArea : public QWidget
{
    Q_OBJECT

public:
    DisplayArea(QWidget *parent = nullptr);
    void getParamsFromManager(GameManager *manager);
    // For the display studio, until the next getParamsFromManager(): another time of the song, or another song
    void showPassage(double time, const std::vector<Measure> &measures, const SharedNotes &example = nullptr);

    // Review mode: the note under the mouse, null if there is none
    const NoteResult *resultAt(const QPointF &position) const;
    void setHighlighted(const NoteResult *result);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    Scene scene;
    QString instrument; // id of the one of the view
    std::unique_ptr<InstrumentView> view;
    const NoteResult *highlighted = nullptr; // only compared
};

#endif // DISPLAYAREA_H
