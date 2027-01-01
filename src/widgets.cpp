#include "widgets.h"
#include "gamemanager.h"
#include "theme.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMetaProperty>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QTimeEdit>
#include <QTimer>
#include <QWheelEvent>
#include <QToolButton>
#include <QToolTip>
#include <QVariantAnimation>
#include <QVBoxLayout>

QString timeText(double seconds)
{
    const int s = std::max(0, int(seconds));
    return QString("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0'));
}

// ---- ClickToEdit ----

ClickToEdit::ClickToEdit(QAbstractSpinBox *spin, const QVariant &defaultValue)
    : QObject(spin), spin(spin), defaultValue(defaultValue)
{
    spin->setButtonSymbols(QAbstractSpinBox::NoButtons);
    spin->setKeyboardTracking(false); //75 is not 7, then 75
    spin->setFocusPolicy(Qt::ClickFocus);
    spin->installEventFilter(this);
    if (QLineEdit *edit = spin->findChild<QLineEdit *>()) edit->installEventFilter(this);
}

bool ClickToEdit::eventFilter(QObject *object, QEvent *event)
{
    const QMetaProperty value = spin->metaObject()->userProperty();
    const bool isTime = qobject_cast<QTimeEdit *>(spin); //there, minutes and seconds are edited separately
    if (event->type() == QEvent::FocusIn && object == spin)
    {
        valueBefore = value.read(spin);
        if (!isTime) QTimer::singleShot(0, spin, &QAbstractSpinBox::selectAll); //after the click moved the cursor
    }
    if (event->type() == QEvent::MouseButtonDblClick && defaultValue.isValid())
    {
        value.write(spin, defaultValue);
        spin->clearFocus();
        return true;
    }
    if (event->type() == QEvent::ShortcutOverride && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape)
    {
        event->accept(); //Escape is for us, not for the full screen
        return true;
    }
    if (event->type() == QEvent::KeyPress && object == spin)
    {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Escape) value.write(spin, valueBefore);
        if (key == Qt::Key_Escape || key == Qt::Key_Return || key == Qt::Key_Enter)
        {
            spin->interpretText();
            spin->clearFocus(); //the shortcuts work again
            return true;
        }
    }
    return QObject::eventFilter(object, event);
}

// ---- Stepper ----

Stepper::Stepper(QAbstractSpinBox *spin, const QVariant &defaultValue)
{
    new ClickToEdit(spin, defaultValue);
    spin->setAlignment(Qt::AlignCenter);
    auto button = [&](const QString &text, void (QAbstractSpinBox::*step)()) {
        QToolButton *b = new QToolButton;
        b->setText(text);
        b->setAutoRepeat(true);
        b->setFocusPolicy(Qt::NoFocus);
        connect(b, &QToolButton::clicked, spin, step);
        return b;
    };
    QHBoxLayout *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(button(QString(QChar(0x2212)), &QAbstractSpinBox::stepDown));
    layout->addWidget(spin);
    layout->addWidget(button("+", &QAbstractSpinBox::stepUp));
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

// ---- ElidedLabel ----

void ElidedLabel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setPen(palette().color(foregroundRole()));
    p.drawText(contentsRect(), int(alignment()), fontMetrics().elidedText(text(), Qt::ElideRight, width()));
}

// ---- ComboBox ----

ComboBox::ComboBox(QWidget *parent) : QComboBox(parent)
{
    //by default the items are drawn like those of a menu, without the selection colors of the list
    setItemDelegate(new QStyledItemDelegate(this));
}

void ComboBox::paintEvent(QPaintEvent *event)
{
    QComboBox::paintEvent(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::Text), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const QPointF c(width() - 15, height() / 2. + 0.5);
    p.drawPolyline(QPolygonF({c + QPointF(-4, -2), c + QPointF(0, 2), c + QPointF(4, -2)}));
}

//scrolling the preferences must not change the list that passes under the mouse : the page gets the event
void ComboBox::wheelEvent(QWheelEvent *event)
{
    event->ignore();
}

// ---- SeekBar ----

static const int knob = 7; //radius

SeekBar::SeekBar(QWidget *parent) : QSlider(Qt::Horizontal, parent)
{
    setRange(0, 1000);
    setPageStep(1);
    setMouseTracking(true);
    setFocusPolicy(Qt::NoFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void SeekBar::setSong(double newDuration, const std::vector<Measure> *newMeasures)
{
    duration = newDuration;
    measures = newMeasures;
    setCursor(duration > 0 ? Qt::PointingHandCursor : Qt::ArrowCursor);
    update();
}

void SeekBar::setLoop(bool on, int begin, int end)
{
    isLoopOn = on;
    loopBegin = begin;
    loopEnd = end;
    update();
}

double SeekBar::timeAt(double x) const { return std::clamp((x - knob) / (width() - 2. * knob), 0., 1.) * duration; }
double SeekBar::xAt(double time) const { return knob + (duration > 0 ? std::clamp(time / duration, 0., 1.) : 0) * (width() - 2. * knob); }

SeekBar::Part SeekBar::partAt(double x) const
{
    if (duration <= 0) return None;
    if (isLoopOn)
    {
        const double toBegin = std::abs(x - xAt(loopBegin)), toEnd = std::abs(x - xAt(loopEnd));
        if (std::min(toBegin, toEnd) <= 5) return toBegin < toEnd ? LoopBegin : LoopEnd;
    }
    return Position;
}

void SeekBar::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    const double y = height() / 2.;
    auto bar = [&](double from, double to, const QColor &color) {
        p.setBrush(color);
        p.drawRoundedRect(QRectF(from, y - 3, to - from, 6), 3, 3);
    };
    bar(knob, width() - knob, QColor(0x3A, 0x3A, 0x40));
    if (duration <= 0) return;

    const double x = knob + value() / 1000. * (width() - 2 * knob);
    if (isLoopOn) bar(xAt(loopBegin), xAt(loopEnd), QColor(0x7D, 0x6A, 0x45));
    bar(knob, x, Theme::ivory);
    if (isLoopOn)
        for (int time : {loopBegin, loopEnd})
        {
            p.setBrush(Theme::loop);
            p.drawRoundedRect(QRectF(xAt(time) - 2, y - 10, 4, 20), 2, 2);
        }
    p.setBrush(Qt::white);
    p.drawEllipse(QPointF(x, y), knob, knob);
}

void SeekBar::drag(double x)
{
    const int time = qRound(timeAt(x));
    const int lastSecond = std::max(1, int(std::ceil(duration)));
    if (dragged == Position) setValue(qRound(timeAt(x) / duration * 1000));
    if (dragged == LoopBegin) loopBegin = std::clamp(time, 0, loopEnd - 1);
    if (dragged == LoopEnd) loopEnd = std::clamp(x >= width() - knob ? lastSecond : time, loopBegin + 1, lastSecond);
    if (dragged == LoopBegin || dragged == LoopEnd) emit loopChanged(loopBegin, loopEnd);
    update();
}

void SeekBar::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) return;
    dragged = partAt(event->position().x());
    if (dragged == Position) drag(event->position().x());
}

void SeekBar::mouseMoveEvent(QMouseEvent *event)
{
    if (duration <= 0) return;
    const double x = event->position().x();
    if (dragged != None) drag(x);

    const double time = timeAt(x);
    QString text = timeText(time);
    if (measures && !measures->empty() && measures->front().time <= time)
    {
        int number = 0;
        for (const Measure &measure : *measures) if (measure.time <= time) number = measure.number;
        text = tr("%1, measure %2").arg(text).arg(number);
    }
    const Part part = dragged != None ? dragged : partAt(x);
    if (part == LoopBegin) text = tr("Loop from %1").arg(timeText(loopBegin));
    if (part == LoopEnd) text = tr("Loop to %1").arg(timeText(loopEnd));
    setCursor(part == Position ? Qt::PointingHandCursor : Qt::SizeHorCursor);
    QToolTip::showText(mapToGlobal(QPoint(int(x) - 20, height() - 14)), text, this);
}

void SeekBar::mouseReleaseEvent(QMouseEvent *) { dragged = None; }

// ---- MessageBar ----

MessageBar::MessageBar(QWidget *parent) : QWidget(parent)
{
    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(1);
    hide();
}

QStringList MessageBar::messages() const
{
    QStringList texts;
    for (QLabel *label : findChildren<QLabel *>()) texts << label->text();
    return texts;
}

void MessageBar::clear()
{
    for (QFrame *row : findChildren<QFrame *>("message")) delete row;
    hide();
}

void MessageBar::remove(const QString &text)
{
    for (QFrame *row : findChildren<QFrame *>("message")) if (row->findChild<QLabel *>()->text() == text)
    {
        row->setParent(nullptr);
        row->deleteLater(); // it may be the action of this message that removes it
    }
    setVisible(!messages().isEmpty());
}

//a colored background that fades away
void MessageBar::highlight(QFrame *row)
{
    QVariantAnimation *animation = row->findChild<QVariantAnimation *>();
    if (!animation)
    {
        animation = new QVariantAnimation(row);
        animation->setStartValue(QColor(245, 166, 35));
        animation->setEndValue(Theme::ivory);
        animation->setDuration(900);
        connect(animation, &QVariantAnimation::valueChanged, row, [row](const QVariant &color) {
            row->setStyleSheet(QString("#message { background: %1; }").arg(color.value<QColor>().name()));
        });
    }
    animation->stop();
    animation->start();
}

void MessageBar::add(const QString &text, const QString &actionText, std::function<void()> action, bool isLasting)
{
    for (QFrame *shown : findChildren<QFrame *>("message")) if (shown->findChild<QLabel *>()->text() == text)
    {
        highlight(shown);
        if (QTimer *timer = shown->findChild<QTimer *>()) timer->start(); //the whole time again
        return;
    }

    QFrame *row = new QFrame;
    row->setObjectName("message");
    QHBoxLayout *layout = new QHBoxLayout(row);
    layout->setContentsMargins(16, 4, 8, 4);
    QLabel *label = new QLabel(text);
    label->setTextFormat(Qt::PlainText); //may contain the name of a file
    label->setWordWrap(true);
    layout->addWidget(label, 1);

    auto remove = [this, row]() {
        row->setObjectName(""); //not a message anymore, even before being deleted
        row->setParent(nullptr);
        row->deleteLater();
        setVisible(!messages().isEmpty());
    };
    if (action)
    {
        QPushButton *button = new QPushButton(actionText);
        button->setFocusPolicy(Qt::NoFocus);
        connect(button, &QPushButton::clicked, this, [remove, action]() { remove(); action(); });
        layout->addWidget(button);
    }
    QToolButton *close = new QToolButton;
    close->setIcon(Theme::icon(Theme::Close, Theme::window));
    close->setToolTip(tr("Close"));
    close->setFocusPolicy(Qt::NoFocus);
    connect(close, &QToolButton::clicked, this, remove);
    layout->addWidget(close);

    if (!isLasting)
    {
        QTimer *timer = new QTimer(row);
        timer->setInterval(8000);
        connect(timer, &QTimer::timeout, this, [this, row, remove]() {
            if (!row->underMouse() && isActiveWindow()) remove(); //otherwise later: it is being used, or nobody has seen it
        });
        timer->start();
    }

    this->layout()->addWidget(row);
    show();
}

// ---- Choices side by side ----

QFrame *segments(QHBoxLayout *&layout)
{
    QFrame *frame = new QFrame;
    frame->setProperty("segments", true);
    layout = new QHBoxLayout(frame);
    layout->setContentsMargins(3, 3, 3, 3);
    layout->setSpacing(0);
    return frame;
}

QPushButton *segment(const QString &text)
{
    QPushButton *button = new QPushButton(text);
    button->setCheckable(true);
    button->setFocusPolicy(Qt::NoFocus);
    return button;
}
