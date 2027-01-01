// The instruments that can be chosen. A new one with strings is only a new line in instrument.cpp.

#ifndef INSTRUMENT_H
#define INSTRUMENT_H

#include <QColor>
#include <QList>
#include <QString>

struct Instrument
{
    struct String { int pitch; QColor color; }; // pitch: MIDI number of the open string

    QString id; // in the settings file
    const char *englishName;
    QList<String> strings; // from the lowest, empty for a piano
    int firstProgram = -1, lastProgram = -1; // General MIDI sounds (from 0) of its tracks, -1 if it does not matter

    static constexpr int maxFret = 20;

    bool hasStrings() const { return !strings.isEmpty(); }
    QString name() const;

    static const QList<Instrument> &all();
    static const Instrument &find(const QString &id); // the piano if it is unknown
};

#endif // INSTRUMENT_H
