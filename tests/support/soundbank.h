// Writes a tiny sound bank (.sf2): each of its instruments plays a sine, of a known frequency for the note 60
#ifndef SOUNDBANK_H
#define SOUNDBANK_H

#include <QByteArray>
#include <QFile>
#include <QList>

#include <cmath>

struct BankPreset { int bank; int program; int frequency; }; // bank 128 for the percussion

inline QString writeBank(const QString &path, const QList<BankPreset> &presets)
{
    const auto number = [](quint32 value, int bytes) {
        QByteArray data;
        for (int i = 0; i < bytes; i++) data += char(value >> (8 * i));
        return data;
    };
    const auto name = [](const QByteArray &text) { return text.leftJustified(20, 0, true); };
    const auto chunk = [&](const QByteArray &id, const QByteArray &data) { return id + number(quint32(data.size()), 4) + data + (data.size() % 2 ? QByteArray(1, 0) : QByteArray()); };
    const int rate = 48000, zeros = 46;

    QByteArray samples, headers, instruments, instrumentBags, instrumentValues, presetHeaders, presetBags, presetValues;
    int position = 0;
    for (int i = 0; i < presets.size(); i++)
    {
        const int length = rate / 10; // 0.1 s, a whole number of periods, repeated
        for (int j = 0; j < length + zeros; j++) samples += number(quint32(j < length ? std::lround(20000 * std::sin(2 * M_PI * presets[i].frequency * j / rate)) : 0), 2);
        headers += name("sample") + number(position, 4) + number(position + length, 4) + number(position, 4) + number(position + length, 4)
                   + number(rate, 4) + number(60, 1) + number(0, 1) + number(0, 2) + number(1, 2);
        position += length + zeros;
        instruments += name("instrument") + number(i, 2);
        instrumentBags += number(2 * i, 2) + number(0, 2);
        instrumentValues += number(54, 2) + number(1, 2) + number(53, 2) + number(i, 2); // repeated, sample
        presetHeaders += name("preset") + number(presets[i].program, 2) + number(presets[i].bank, 2) + number(i, 2) + QByteArray(12, 0);
        presetBags += number(i, 2) + number(0, 2);
        presetValues += number(41, 2) + number(i, 2); // instrument
    }
    const quint32 count = quint32(presets.size());
    headers += name("EOS") + QByteArray(26, 0);
    instruments += name("EOI") + number(count, 2);
    instrumentBags += number(2 * count, 2) + number(0, 2);
    instrumentValues += QByteArray(4, 0);
    presetHeaders += name("EOP") + number(0, 2) + number(0, 2) + number(count, 2) + QByteArray(12, 0);
    presetBags += number(count, 2) + number(0, 2);
    presetValues += QByteArray(4, 0);

    const QByteArray info = chunk("ifil", number(2, 2) + number(1, 2)) + chunk("isng", QByteArray("EMU8000\0", 8)) + chunk("INAM", QByteArray("Test\0\0", 6));
    const QByteArray values = chunk("phdr", presetHeaders) + chunk("pbag", presetBags) + chunk("pmod", QByteArray(10, 0)) + chunk("pgen", presetValues)
                              + chunk("inst", instruments) + chunk("ibag", instrumentBags) + chunk("imod", QByteArray(10, 0)) + chunk("igen", instrumentValues) + chunk("shdr", headers);
    const QByteArray content = chunk("RIFF", "sfbk" + chunk("LIST", "INFO" + info) + chunk("LIST", "sdta" + chunk("smpl", samples)) + chunk("LIST", "pdta" + values));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) qFatal("cannot write the sound bank");
    file.write(content);
    return path;
}

#endif
