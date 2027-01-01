#include "instrumentview.h"

#include <algorithm>

const QColor InstrumentView::wrongNoteColor(220, 30, 30);

QColor Scene::trackColor(int track) const
{
    return trackColors.at(std::min(track, int(trackColors.size()) - 1)); // the last color is for "track 8 or more"
}

QColor Scene::lineColor(int alpha) const
{
    QColor color = backgroundColor.lightness() > 128 ? Qt::black : Qt::white;
    color.setAlpha(alpha);
    return color;
}
