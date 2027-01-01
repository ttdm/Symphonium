// Guitar Pro 3, 4 and 5: everything is written one after the other, so what is not used has to be read too.
// The format is not published. It is documented by the PyGuitarPro and TuxGuitar projects.
#include "guitarproscore.h"

#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <optional>

using namespace GuitarPro;

namespace {
class Reader
{
public:
    explicit Reader(const QByteArray &data) : data(data) {}
    Score read();

private:
    void skip(int count)
    {
        if (count < 0 || count > data.size() - position) throw Error("unexpected end");
        position += count;
    }
    const char *take(int count) { skip(count); return data.constData() + position - count; }
    int u8() { return uchar(*take(1)); }
    int i8() { return qint8(*take(1)); }
    int i16() { return qFromLittleEndian<qint16>(take(2)); }
    int i32() { return qFromLittleEndian<qint32>(take(4)); }
    int count(int max) { const int n = i32(); if (n < 0 || n > max) throw Error("unlikely number"); return n; }
    QString text(int room) { const int size = u8(); return QString::fromLatin1(take(room), std::min(size, room)); } // in a place of a fixed size
    void skipText() { const int size = i32(); u8(); skip(std::max(0, size - 1)); }

    bool isAfter500() const { return version > 500; }

    void readHeader();
    void readBars(int number);
    Track readTrack(int index);
    void skipSoundEngine();
    void readVoice(Track &track, std::vector<Beat> &beats, Bar &bar);
    double readBeat(Track &track, std::vector<Beat> &beats, Bar &bar, double start);
    void skipChord();
    void skipBeatEffects();
    void skipStroke() { skip(2); }
    void skipBend() { skip(5); const int points = count(1000); skip(points * 9); }
    std::optional<int> readMixChange(); // the new tempo
    Note readNote();
    void skipNoteEffects();

    const QByteArray data;
    int position = 0;
    int version = 0; // 406 for 4.06
    Score score;
    int programs[64] = {};
};

Score Reader::read()
{
    const QString name = text(30);
    const int dot = name.indexOf('.');
    version = dot > 0 ? name.mid(dot - 1, 1).toInt() * 100 + name.mid(dot + 1, 2).toInt() : 0;
    if (version < 300 || version >= 600) throw Error("unknown version");

    readHeader();
    const int bars = count(20000), tracks = count(500);
    readBars(bars);
    for (int i = 0; i < tracks; i++) score.tracks.push_back(readTrack(i));
    if (version >= 500) skip(version == 500 ? 2 : 1);

    for (Bar &bar : score.bars)
        for (Track &track : score.tracks)
        {
            track.bars.emplace_back();
            for (int voice = 0; voice < (version >= 500 ? 2 : 1); voice++) readVoice(track, track.bars.back(), bar);
            if (version >= 500 && position < data.size()) skip(1); // line break
        }
    return score;
}

void Reader::readHeader()
{
    for (int i = 0; i < (version >= 500 ? 9 : 8); i++) skipText(); // title, artist...
    const int notices = count(100000);
    for (int i = 0; i < notices; i++) skipText();
    if (version < 500) skip(1); // triplet feel
    if (version >= 400) // lyrics
    {
        skip(4);
        for (int i = 0; i < 5; i++) { skip(4); skip(i32()); }
    }
    if (version >= 500)
    {
        if (isAfter500()) skip(8 + 11); // master effects
        skip(7 * 4 + 2); // page setup
        for (int i = 0; i < 10; i++) skipText();
        skipText(); // name of the tempo
    }
    score.tempo = i32();
    if (isAfter500()) skip(1);
    if (version >= 500) skip(1 + 4); // key, octave
    else if (version >= 400) skip(4 + 1);
    else skip(4);
    for (int &program : programs) { program = std::max(0, i32()); skip(8); }
    if (version >= 500) skip(19 * 2 + 4); // directions, reverb
}

void Reader::readBars(int number)
{
    for (int i = 0; i < number; i++)
    {
        Bar bar;
        if (i > 0) { bar.beats = score.bars.back().beats; bar.beatValue = score.bars.back().beatValue; }
        if (version >= 500 && i > 0) skip(1);
        const int flags = u8();
        if (flags & 0x01) bar.beats = i8();
        if (flags & 0x02) bar.beatValue = i8();
        if (bar.beats < 1 || bar.beatValue < 1) throw Error("wrong time signature");
        bar.isRepeatStart = flags & 0x04;
        if (flags & 0x08) bar.plays = i8() + (version >= 500 ? 0 : 1); // before, the first time was not counted
        if (version < 500 && flags & 0x10)
        {
            // up to this number, without the previous endings of the repeat
            const int last = std::min(u8(), 31);
            bar.endings = (1u << last) - 1;
            for (int j = i - 1; j >= 0 && !score.bars[j].isRepeatStart; j--) bar.endings &= ~score.bars[j].endings;
        }
        if (flags & 0x20) { skipText(); skip(4); } // marker
        if (flags & 0x40) skip(2); // key
        if (version >= 500)
        {
            if (flags & 0x10) bar.endings = u8();
            if (flags & 0x03) skip(4); // beams
            if (!(flags & 0x10)) skip(1);
            skip(1); // triplet feel
        }
        score.bars.push_back(bar);
    }
}

Track Reader::readTrack(int index)
{
    Track track;
    if (version == 500 || (version > 500 && index == 0)) skip(1);
    track.isPercussion = u8() & 0x01;
    track.name = text(40).trimmed();
    const int strings = count(7);
    for (int i = 0; i < 7; i++)
    {
        const int pitch = i32();
        if (i < strings) track.tuning.insert(track.tuning.begin(), pitch); // the highest is written first
    }
    skip(4); // port
    const int channel = i32() - 1;
    skip(4 + 4); // other channel, number of frets
    const int capo = std::clamp(i32(), 0, 30);
    for (int &pitch : track.tuning) pitch += capo;
    skip(4); // color
    if (channel >= 0 && channel < 64) track.program = programs[channel];
    if (channel == 9) track.isPercussion = true;
    if (version >= 500)
    {
        skip(2 + 3 + 3 * 4 + 12);
        skipSoundEngine();
        if (isAfter500()) { skip(4); skipText(); skipText(); }
    }
    return track;
}

void Reader::skipSoundEngine() { skip(version == 500 ? 3 * 4 + 3 : 4 * 4); }

void Reader::readVoice(Track &track, std::vector<Beat> &beats, Bar &bar)
{
    const int number = count(10000);
    double start = 0;
    for (int i = 0; i < number; i++) start += readBeat(track, beats, bar, start);
}

double Reader::readBeat(Track &track, std::vector<Beat> &beats, Bar &bar, double start)
{
    Beat beat;
    beat.start = start;
    const int flags = u8();
    const bool isEmpty = flags & 0x40 ? u8() == 0 : false;

    const int value = i8(); // -2: whole note ... 0: quarter note ... 4: sixty-fourth note
    if (value < -4 || value > 8) throw Error("wrong duration");
    beat.duration = std::pow(2., -value) * (flags & 0x01 ? 1.5 : 1);
    if (flags & 0x20)
    {
        const int tuplet = i32(); // as many notes as in the previous power of 2
        if (tuplet > 2 && tuplet < 64 && tuplet & (tuplet - 1)) beat.duration *= std::pow(2., std::ceil(std::log2(tuplet)) - 1) / tuplet;
    }
    if (flags & 0x02) skipChord();
    if (flags & 0x04) skipText();
    if (flags & 0x08) skipBeatEffects();
    if (flags & 0x10) if (const std::optional<int> tempo = readMixChange()) bar.tempos[start] = *tempo;

    const int strings = u8();
    for (int i = 0; i < 7; i++)
    {
        if (!(strings & 1 << (6 - i)) || i >= int(track.tuning.size())) continue;
        Note note = readNote();
        note.string = int(track.tuning.size()) - 1 - i;
        beat.notes.push_back(note);
    }
    if (version >= 500 && i16() & 0x0800) skip(1);

    if (isEmpty) return 0;
    beats.push_back(beat);
    return beat.duration;
}

void Reader::skipChord()
{
    if (u8() == 0) // old format
    {
        skipText();
        if (i32() != 0) skip(6 * 4);
    }
    else if (version >= 400) skip(1 + 3 + 3 + 2 * 4 + 1 + 23 + 3 + 4 + 7 * 4 + 1 + 15 + 7 + 1 + 7 + 1);
    else skip(1 + 3 + 5 * 4 + 1 + 23 + 3 * 4 + 4 + 6 * 4 + 7 * 4 + 7 + 1);
}

void Reader::skipBeatEffects()
{
    const int flags = u8();
    if (version >= 400)
    {
        const int flags2 = u8();
        if (flags & 0x20) skip(1);
        if (flags2 & 0x04) skipBend(); // tremolo bar
        if (flags & 0x40) skipStroke();
        if (flags2 & 0x02) skip(1);
        return;
    }
    if (flags & 0x20) skip(1 + 4);
    if (flags & 0x40) skipStroke();
}

std::optional<int> Reader::readMixChange()
{
    skip(1); // instrument
    if (version >= 500) { skipSoundEngine(); if (version == 500) skip(1); }
    int changes = 0;
    for (int i = 0; i < 6; i++) if (i8() >= 0) changes++;
    if (version >= 500) skipText();
    const int tempo = i32();
    skip(changes); // durations of the transitions
    if (tempo >= 0) skip(isAfter500() ? 2 : 1);
    if (version >= 400) skip(1);
    if (version >= 500) skip(1); // wah
    if (isAfter500()) { skipText(); skipText(); }
    return tempo > 0 ? std::optional<int>(tempo) : std::nullopt;
}

Note Reader::readNote()
{
    Note note;
    const int flags = u8();
    if (flags & 0x20) note.isTied = u8() == 2;
    if (version < 500 && flags & 0x01) skip(2);
    if (flags & 0x10) note.velocity = velocityOf(i8());
    if (flags & 0x20) note.fret = std::clamp(i8(), 0, 99);
    if (flags & 0x80) skip(2); // fingers
    if (version >= 500) { if (flags & 0x01) skip(8); skip(1); }
    if (flags & 0x08) skipNoteEffects();
    return note;
}

void Reader::skipNoteEffects()
{
    const int flags = u8(), flags2 = version >= 400 ? u8() : 0;
    if (flags & 0x01) skipBend();
    if (flags & 0x10) skip(version >= 500 ? 5 : 4); // grace note
    if (flags2 & 0x04) skip(1); // tremolo picking
    if (flags2 & 0x08) skip(1); // slide
    if (flags2 & 0x10) // harmonic
    {
        const int type = i8();
        if (version >= 500) skip(type == 2 ? 3 : type == 3 ? 1 : 0);
    }
    if (flags2 & 0x20) skip(2); // trill
}
}

Score GuitarPro::readBinary(const QByteArray &data) { return Reader(data).read(); }
