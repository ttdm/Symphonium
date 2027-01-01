// The screen of the Review mode: the summary on the left, the whole song above the view of the instrument.
// In the other modes, only the view of the instrument is visible.

#ifndef REVIEWPANEL_H
#define REVIEWPANEL_H

#include "gamemanager.h"

#include <QFrame>
#include <QPixmap>

class DisplayArea;
class QButtonGroup;
class QCheckBox;
class QComboBox;
class QHBoxLayout;
class QLabel;
class QScrollArea;
class QTableWidget;
class QVBoxLayout;

// A result, with what is needed to show it anywhere
struct ReviewRow
{
    const NoteResult *result;
    double time; // of the song, or of the player for an extra note
    int pitch, track;
};

// One point for each note, in the whole song. Click or drag to choose the part shown below.
class ReviewTimeline : public QWidget
{
    Q_OBJECT
public:
    ReviewTimeline();
    struct Content
    {
        std::vector<ReviewRow> rows;
        SharedReview review; // keeps the results alive
        std::vector<ReviewSummary::Passage> passages;
        std::vector<Measure> measures;
        double duration = 0;
        bool isLevelReview = false, hasLevels = false;
    };
    void setContent(Content content);
    void setPeriod(double begin, double length);
    std::function<QStringList(const ReviewRow &)> describe;
signals:
    void timeChosen(double time); // the middle of the period
protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void changeEvent(QEvent *event) override;
private:
    Content content;
    double begin = 0, length = 1;
    QPixmap background; // everything but the period
    std::vector<std::pair<QPointF, const ReviewRow *>> points;
    QRectF plot() const;
    double xAt(double time) const;
    void paintBackground();
};

class ReviewPanel : public QWidget
{
    Q_OBJECT
public:
    ReviewPanel(GameManager &manager, DisplayArea *displayArea);
    void setOn(bool on);
    bool hasReview() const { return shown != nullptr; }
    void refresh();    // the review of the manager is another one
    void followSong(); // often called, to show the current time
    void step(double periods); // move by a part of the period that is shown, or by several of them
signals:
    void replay(double begin, double end); // work on a passage
protected:
    bool eventFilter(QObject *object, QEvent *event) override; // the mouse above the instrument
private:
    enum Tab { Timings, Levels, Mistakes };
    GameManager &manager;
    DisplayArea *displayArea;
    bool isOn = false;
    int tab = Timings;
    std::shared_ptr<const ReviewedTake> shown;
    std::vector<ReviewRow> rows; // of the chosen track

    QScrollArea *summaryArea;
    QWidget *tools, *legend;
    QButtonGroup *tabs;
    QCheckBox *removeOffset;
    QFrame *trackButtons;
    QHBoxLayout *trackLayout;
    ReviewTimeline *timeline;
    QTableWidget *mistakes;
    QLabel *empty;

    void reload(); // everything that is shown
    void findRows();
    void showSummary();
    void showTracks();
    void showMistakes();
    void goTo(double time);
    bool isNotable(const ReviewRow &row) const; // clearly wrong
    QString placeOf(const ReviewRow &row) const;
    QStringList describe(const ReviewRow &row, bool isShort) const;
};

#endif // REVIEWPANEL_H
