// Look of the application: dark and ivory, the same on every system. Bright colors are kept for the notes.

#ifndef THEME_H
#define THEME_H

#include <QColor>
#include <QIcon>

class QApplication;

namespace Theme
{
    const QColor ivory(0xF4, 0xF0, 0xE6);
    const QColor window(0x1B, 0x1B, 0x1E);
    const QColor field(0x14, 0x14, 0x16);
    const QColor softText(0xA5, 0xA2, 0x9B);
    const QColor loop(0xF5, 0xA6, 0x23);

    void apply(QApplication &app);

    enum Icon { Library, Back, Play, Pause, Stop, Forward, Volume, Settings, Close, Metronome, Down };
    QIcon icon(Icon icon, const QColor &color = QColor(0xD9, 0xD6, 0xCD));
    QIcon colorIcon(const QColor &color); // small rounded square
}

#endif // THEME_H
