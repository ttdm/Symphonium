// Small widgets of the main window.

#ifndef WIDGETS_H
#define WIDGETS_H

#include <QAbstractSpinBox>
#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QSlider>
#include <QVariant>

#include <functional>
#include <vector>

class QHBoxLayout;
class QPushButton;
struct Measure;

QString timeText(double seconds); // 1:04

// Makes the value of a spin box easy to type: click on it, type, then Enter. Escape cancels.
// A double click sets the default value back, if there is one.
class ClickToEdit : public QObject
{
    Q_OBJECT
public:
    explicit ClickToEdit(QAbstractSpinBox *spin, const QVariant &defaultValue = QVariant());
protected:
    bool eventFilter(QObject *object, QEvent *event) override;
private:
    QAbstractSpinBox *spin;
    QVariant defaultValue, valueBefore;
};

// [-] value [+]
class Stepper : public QFrame
{
    Q_OBJECT
public:
    explicit Stepper(QAbstractSpinBox *spin, const QVariant &defaultValue = QVariant());
};

// Label cut with "..." when there is not enough room
class ElidedLabel : public QLabel
{
    Q_OBJECT
public:
    using QLabel::QLabel;
    QSize minimumSizeHint() const override { return QSize(40, QLabel::minimumSizeHint().height()); }
protected:
    void paintEvent(QPaintEvent *event) override;
};

// Choices side by side, only one is checked: put the segments in the layout of the frame, and in a QButtonGroup
QFrame *segments(QHBoxLayout *&layout);
QPushButton *segment(const QString &text);

// Draws what the style sheet removes: the arrow, and the item under the mouse
class ComboBox : public QComboBox
{
    Q_OBJECT
public:
    explicit ComboBox(QWidget *parent = nullptr);
protected:
    void paintEvent(QPaintEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
};

// Position in the song, with the part that is repeated
class SeekBar : public QSlider
{
    Q_OBJECT
public:
    explicit SeekBar(QWidget *parent = nullptr);
    void setSong(double duration, const std::vector<Measure> *measures); // duration 0 : no song
    void setLoop(bool on, int begin, int end); // in seconds
    QSize sizeHint() const override { return QSize(300, 36); }
    QSize minimumSizeHint() const override { return QSize(120, 36); }
signals:
    void loopChanged(int begin, int end); // the user moved one of its bounds
protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
private:
    double timeAt(double x) const;
    double xAt(double time) const;
    void drag(double x);
    enum Part { None, Position, LoopBegin, LoopEnd } dragged = None;
    Part partAt(double x) const;
    double duration = 0;
    const std::vector<Measure> *measures = nullptr;
    bool isLoopOn = false;
    int loopBegin = 0, loopEnd = 0;
};

// Messages shown in the window, without stopping the user. They leave by themselves, and a message that
// is given again while it is displayed is highlighted: otherwise it would seem that nothing happened
class MessageBar : public QWidget
{
    Q_OBJECT
public:
    explicit MessageBar(QWidget *parent = nullptr);
    void add(const QString &text, const QString &actionText = QString(), std::function<void()> action = {}, bool isLasting = false); // a lasting one stays until it is closed or removed
    void remove(const QString &text);
    QStringList messages() const;
    void clear();

private:
    static void highlight(QFrame *row);
};

#endif // WIDGETS_H
