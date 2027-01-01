#include "theme.h"

#include <QApplication>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QProxyStyle>
#include <QStyleOption>
#include <QStyleHints>

// Check boxes that can be seen on a dark background
class Style : public QProxyStyle
{
public:
    Style() : QProxyStyle("Fusion") {}
    int pixelMetric(PixelMetric metric, const QStyleOption *option, const QWidget *widget) const override
    {
        if (metric == PM_IndicatorWidth || metric == PM_IndicatorHeight) return 18;
        return QProxyStyle::pixelMetric(metric, option, widget);
    }
    void drawPrimitive(PrimitiveElement element, const QStyleOption *option, QPainter *p, const QWidget *widget) const override
    {
        if (element != PE_IndicatorCheckBox) return QProxyStyle::drawPrimitive(element, option, p, widget);
        const bool checked = option->state & State_On, active = option->state & (State_MouseOver | State_HasFocus);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(QPen(checked || active ? Theme::ivory : QColor(0x77, 0x75, 0x70), 1.2));
        p->setBrush(checked ? Theme::ivory : Theme::field);
        const QRectF box = QRectF(option->rect).adjusted(1, 1, -1, -1);
        p->drawRoundedRect(box, 4, 4);
        if (checked)
        {
            p->setPen(QPen(Theme::window, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p->drawPolyline(QPolygonF({box.topLeft() + QPointF(4, 8), box.topLeft() + QPointF(7, 11), box.topLeft() + QPointF(12, 5)}));
        }
        p->restore();
    }
};

void Theme::apply(QApplication &app)
{
    app.setStyle(new Style);
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    app.styleHints()->setColorScheme(Qt::ColorScheme::Dark); //title bar on Windows and macOS
#endif

    const QColor text(0xEF, 0xEC, 0xE4), button(0x2A, 0x2A, 0x2F), disabled(0x6E, 0x6C, 0x68);
    QPalette palette;
    palette.setColor(QPalette::Window, window);
    palette.setColor(QPalette::WindowText, text);
    palette.setColor(QPalette::Base, field);
    palette.setColor(QPalette::AlternateBase, window);
    palette.setColor(QPalette::Text, text);
    palette.setColor(QPalette::PlaceholderText, softText);
    palette.setColor(QPalette::Button, button);
    palette.setColor(QPalette::ButtonText, text);
    palette.setColor(QPalette::BrightText, ivory);
    palette.setColor(QPalette::Highlight, ivory);
    palette.setColor(QPalette::HighlightedText, window);
    palette.setColor(QPalette::ToolTipBase, ivory);
    palette.setColor(QPalette::ToolTipText, window);
    palette.setColor(QPalette::Link, ivory);
    for (QPalette::ColorRole role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        palette.setColor(QPalette::Disabled, role, disabled);
    app.setPalette(palette);

    app.setStyleSheet(R"(
        QToolTip { background: #F4F0E6; color: #1B1B1E; border: 0; padding: 4px 6px; }
        QMenuBar { background: #1B1B1E; color: #B9B6AE; padding: 2px 8px; }
        QMenuBar::item { padding: 4px 10px; border-radius: 5px; background: transparent; }
        QMenuBar::item:selected { background: #2A2A2F; color: #EFECE4; }
        QMenu { background: #242428; border: 1px solid #3A3A40; padding: 5px; }
        QMenu::item { padding: 6px 28px 6px 26px; border-radius: 5px; }
        QMenu::item:selected { background: #F4F0E6; color: #1B1B1E; }
        QMenu::item:disabled { color: #6E6C68; background: transparent; }
        QMenu::separator { height: 1px; background: #3A3A40; margin: 5px 8px; }

        #topBar, #playBar { border-bottom: 1px solid #2D2D32; }
        #bottomBar { border-top: 1px solid #2D2D32; }
        #songTitle { font-weight: 600; }
        #songComposer, QLabel[soft="true"] { color: #A5A29B; }
        QLabel[section="true"] { font-weight: 600; }

        QPushButton, QToolButton { background: #2A2A2F; border: 0; border-radius: 8px; padding: 0 14px; min-height: 36px; }
        QToolButton { padding: 0; min-width: 36px; }
        QPushButton:hover, QToolButton:hover { background: #37373D; }
        QPushButton:pressed, QToolButton:pressed { background: #47474E; }
        QPushButton:focus, QToolButton:focus { outline: none; }
        QPushButton:checked { background: #F4F0E6; color: #1B1B1E; }
        #metronome { padding: 0 8px; }
        #metronome:disabled { background: transparent; }
        #metronomeVolume { background: transparent; min-width: 20px; }
        #metronomeVolume:hover { background: #37373D; }
        #metronomeVolume::menu-indicator { image: none; }
        QToolButton[flat="true"] { background: transparent; }
        QToolButton[flat="true"]:hover { background: #2A2A2F; }
        #playButton { background: #F4F0E6; border-radius: 22px; min-width: 44px; min-height: 44px; }
        #playButton:hover { background: #FFFFFF; }

        #modes, QFrame[segments="true"] { background: #111113; border-radius: 9px; }
        #modes QPushButton, QFrame[segments="true"] QPushButton { background: transparent; color: #B9B6AE; font-weight: 600; border-radius: 7px; min-height: 30px; }
        #modes QPushButton:hover, QFrame[segments="true"] QPushButton:hover { color: #EFECE4; }
        #modes QPushButton:checked, QFrame[segments="true"] QPushButton:checked { background: #F4F0E6; color: #1B1B1E; }

        .Stepper { background: #2A2A2F; border-radius: 8px; }
        .Stepper QToolButton { background: transparent; min-width: 32px; }
        .Stepper QToolButton:hover { background: #37373D; }
        QAbstractSpinBox { background: #141416; border: 1px solid transparent; border-radius: 5px; min-height: 28px; padding: 0 4px; }
        QAbstractSpinBox:hover { border-color: #47474E; }
        QAbstractSpinBox:focus { border-color: #F4F0E6; }

        QComboBox { background: #2A2A2F; border: 0; border-radius: 8px; padding: 0 10px; min-height: 36px; }
        QComboBox:hover { background: #37373D; }
        QComboBox::drop-down { border: 0; width: 22px; }
        QComboBox QAbstractItemView { background: #242428; border: 1px solid #3A3A40; padding: 4px; outline: 0;
                                      selection-background-color: #F4F0E6; selection-color: #1B1B1E; }
        QComboBox QAbstractItemView::item { min-height: 28px; padding: 0 6px; border-radius: 5px; }
        QComboBox QAbstractItemView::item:selected { background: #F4F0E6; color: #1B1B1E; }

        #libraryPanel { background: #202024; }
        #libraryPanel QLineEdit { background: #141416; border: 1px solid transparent; border-radius: 8px; padding: 0 8px; min-height: 34px; }
        #libraryPanel QLineEdit:focus { border-color: #F4F0E6; }
        #libraryPanel QTreeWidget { background: #202024; border: 0; outline: 0; }
        #libraryPanel QPushButton { background: transparent; border: 1px solid #47474E; min-height: 34px; padding: 0 6px; }
        #libraryPanel QPushButton:hover { background: #2A2A2F; }

        #midiStatus { background: transparent; color: #B9B6AE; text-align: left; padding: 0 8px; min-height: 26px; }
        #midiStatus:hover { background: #2A2A2F; }
        #message { background: #F4F0E6; }
        #message QLabel { color: #1B1B1E; }
        #message QPushButton { background: transparent; color: #1B1B1E; font-weight: 600; text-decoration: underline; min-height: 28px; }
        #message QToolButton { background: transparent; min-height: 28px; }
        #reviewSummary, #reviewSummary > QWidget > QWidget { background: #202024; }
        #displayStudio, #displayStudio > QWidget > QWidget { background: #202024; }
        #displayStudio QLabel { background: transparent; }
        #displayStudio QSlider, #keyboardVolume { background: transparent; min-height: 24px; }
        #displayStudio QSlider::groove:horizontal, #keyboardVolume::groove:horizontal { background: #47474E; height: 4px; border-radius: 2px; }
        #displayStudio QSlider::sub-page:horizontal, #keyboardVolume::sub-page:horizontal { background: #F4F0E6; border-radius: 2px; }
        #displayStudio QSlider::handle:horizontal, #keyboardVolume::handle:horizontal { background: #F4F0E6; width: 16px; margin: -6px 0; border-radius: 8px; }
        #keyboardVolume::sub-page:horizontal:disabled, #keyboardVolume::handle:horizontal:disabled { background: #6A6A72; }
        #reviewSummary { border-right: 1px solid #2D2D32; }
        #reviewSummary QLabel { background: transparent; }
        QLabel[small="true"] { color: #A5A29B; font-size: 12px; }
        #passage { background: #2A2A2F; border-radius: 8px; }
        #passage QPushButton { background: transparent; border: 1px solid #47474E; min-height: 30px; padding: 0 10px; }
        #passage QPushButton:hover { background: #37373D; }
        #passage QPushButton[main="true"] { background: #F4F0E6; color: #1B1B1E; border-color: #F4F0E6; font-weight: 600; }
        #passage QPushButton[main="true"]:hover { background: #FFFFFF; }
        #removeOffset { color: #A5A29B; }
        #reviewMistakes { background: #1B1B1E; border: 0; outline: 0; margin: 0 14px; }
        #reviewMistakes::item { border-bottom: 1px solid #2D2D32; padding: 0 8px; }
        #reviewMistakes::item:hover { background: #2A2A2F; }
        #reviewMistakes::item:selected { background: #37373D; color: #EFECE4; }
        #reviewMistakes QHeaderView::section { background: #1B1B1E; color: #A5A29B; border: 0; border-bottom: 1px solid #2D2D32; padding: 6px 8px; }
        #settingsPanel { background: #242428; border: 1px solid #3A3A40; }
        QSplitter::handle { background: #2D2D32; }
        QScrollArea { border: 0; }
        QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }
        QScrollBar::handle:vertical { background: #47474E; border-radius: 4px; min-height: 30px; margin: 1px; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
    )");
}

//the icons are drawn on a 24 x 24 grid
static void paintIcon(QPainter &p, Theme::Icon icon, const QColor &color)
{
    const QPen line(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    auto fill = [&](std::initializer_list<QPointF> points) {
        QPainterPath path;
        path.addPolygon(QPolygonF(QList<QPointF>(points)));
        path.closeSubpath();
        p.setPen(QPen(color, 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(color);
        p.drawPath(path);
    };
    auto stroke = [&]() { p.setPen(line); p.setBrush(Qt::NoBrush); };
    switch (icon)
    {
    case Theme::Library:
        stroke();
        p.drawRoundedRect(QRectF(4, 5, 16, 14), 2, 2);
        p.drawLine(QPointF(10, 5), QPointF(10, 19));
        break;
    case Theme::Back:
        fill({{12, 6}, {12, 18}, {4, 12}});
        fill({{20, 6}, {20, 18}, {12, 12}});
        break;
    case Theme::Forward:
        fill({{12, 6}, {12, 18}, {20, 12}});
        fill({{4, 6}, {4, 18}, {12, 12}});
        break;
    case Theme::Play: fill({{8.5, 5}, {19.5, 12}, {8.5, 19}}); break;
    case Theme::Pause:
        fill({{7, 5.5}, {10, 5.5}, {10, 18.5}, {7, 18.5}});
        fill({{14, 5.5}, {17, 5.5}, {17, 18.5}, {14, 18.5}});
        break;
    case Theme::Stop: fill({{7, 7}, {17, 7}, {17, 17}, {7, 17}}); break;
    case Theme::Volume:
        fill({{4, 10}, {7.5, 10}, {12, 6.5}, {12, 17.5}, {7.5, 14}, {4, 14}});
        stroke();
        p.drawArc(QRectF(11, 8.5, 7, 7), -60 * 16, 120 * 16);
        break;
    case Theme::Settings:
        stroke();
        p.drawLine(QPointF(4, 8), QPointF(12.5, 8));
        p.drawLine(QPointF(17.5, 8), QPointF(20, 8));
        p.drawEllipse(QPointF(15, 8), 2.2, 2.2);
        p.drawLine(QPointF(4, 16), QPointF(6.5, 16));
        p.drawLine(QPointF(11.5, 16), QPointF(20, 16));
        p.drawEllipse(QPointF(9, 16), 2.2, 2.2);
        break;
    case Theme::Close:
        stroke();
        p.drawLine(QPointF(7, 7), QPointF(17, 17));
        p.drawLine(QPointF(17, 7), QPointF(7, 17));
        break;
    case Theme::Metronome:
        stroke();
        p.drawPolygon(QPolygonF(QList<QPointF>{{9.5, 4}, {14.5, 4}, {18, 20}, {6, 20}}));
        p.drawLine(QPointF(12, 16), QPointF(18.5, 6.5));
        p.drawLine(QPointF(7, 16), QPointF(17, 16));
        break;
    case Theme::Down:
        stroke();
        p.drawPolyline(QPolygonF(QList<QPointF>{{6, 9}, {12, 15}, {18, 9}}));
        break;
    }
}

template <class Paint> static QIcon drawIcon(int size, Paint paint)
{
    QIcon icon;
    for (int scale : {1, 2, 3}) //for the high resolution screens
    {
        QPixmap pixmap(size * scale, size * scale);
        pixmap.fill(Qt::transparent);
        QPainter p(&pixmap);
        p.setRenderHint(QPainter::Antialiasing);
        p.scale(scale, scale);
        paint(p);
        p.end();
        pixmap.setDevicePixelRatio(scale);
        icon.addPixmap(pixmap);
    }
    return icon;
}

QIcon Theme::icon(Icon which, const QColor &color)
{
    return drawIcon(24, [&](QPainter &p) { paintIcon(p, which, color); });
}

QIcon Theme::colorIcon(const QColor &color)
{
    return drawIcon(16, [&](QPainter &p) {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(2, 2, 12, 12), 3, 3);
    });
}
