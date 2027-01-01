#include "instrument.h"

#include <QCoreApplication>

QString Instrument::name() const { return QCoreApplication::translate("Instrument", englishName); }

const QList<Instrument> &Instrument::all()
{
    // No red: it is the color of the wrong notes
    static const QColor green("#4CAF50"), blue("#318CE7"), orange("#F5A623"), pink("#F06EAA"), cyan("#26C6DA"), purple("#B79CFF");
    static const String b0{23, cyan}, e1{28, green}, a1{33, blue}, d2{38, orange}, g2{43, pink}, c3{48, purple};
    static const QList<Instrument> instruments = {
        {"piano", QT_TRANSLATE_NOOP("Instrument", "Piano"), {}},
        {"bass4", QT_TRANSLATE_NOOP("Instrument", "4-string bass"), {e1, a1, d2, g2}, 32, 39},
        {"bass5", QT_TRANSLATE_NOOP("Instrument", "5-string bass"), {b0, e1, a1, d2, g2}, 32, 39},
        {"bass6", QT_TRANSLATE_NOOP("Instrument", "6-string bass"), {b0, e1, a1, d2, g2, c3}, 32, 39},
        {"guitar", QT_TRANSLATE_NOOP("Instrument", "Guitar"), {{40, green}, {45, blue}, {50, orange}, {55, pink}, {59, cyan}, {64, purple}}, 24, 31},
    };
    return instruments;
}

const Instrument &Instrument::find(const QString &id)
{
    for (const Instrument &instrument : all()) if (instrument.id == id) return instrument;
    return all().first();
}
