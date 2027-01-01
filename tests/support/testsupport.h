// Helpers shared by the tests: isolated environment, MIDI files, analysis of the messages sent
#ifndef TESTSUPPORT_H
#define TESTSUPPORT_H

#include <QtTest>

#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <sstream>

#include "gamemanager.h"

// Temporary home, current folder and MIDI ports, so that a test never reads nor writes the user's settings
class Sandbox
{
public:
    Sandbox()
    {
        QStandardPaths::setTestModeEnabled(true);
        qputenv("HOME", dir.path().toLocal8Bit());
        QDir(configFolder()).removeRecursively(); // on Windows it is not in the temporary folder
        QDir::setCurrent(dir.path());
        RtMidiIn::ports = {"Keyboard"};
        RtMidiOut::ports = {"Synth"};
    }
    ~Sandbox() { QDir::setCurrent(QDir::rootPath()); }

    QString path(const QString &name) const { return dir.filePath(name); }
    static QString configFolder() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/symphonium"; }

private:
    QTemporaryDir dir;
};

struct Note { int track; double start; double end; int pitch; };

// Write a MIDI file, times are in seconds
inline QString writeMidi(const QString &path, const QList<Note> &notes, int tracks = 1, std::function<void(smf::MidiFile &)> extra = {})
{
    smf::MidiFile file;
    file.setTicksPerQuarterNote(1000);
    if (tracks > 1) file.addTracks(tracks - 1);
    file.addTempo(0, 0, 60); // 1 tick = 1 ms
    for (const Note &n : notes)
    {
        file.addNoteOn(n.track, std::lround(n.start * 1000), 0, n.pitch, 80);
        file.addNoteOff(n.track, std::lround(n.end * 1000), 0, n.pitch, 0);
    }
    if (extra) extra(file);
    file.sortTracks();
    std::ostringstream out;
    file.write(out);
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) qFatal("cannot write the test file");
    f.write(QByteArray::fromStdString(out.str()));
    return path;
}

// Start playing a file, without any real time: use play() to go forward
inline void load(GameManager &m, const QString &path)
{
    m.createRTMIDIobjects();
    m.isMIDIDeviceReady = true;
    m.selectMIDIFile(path);
    m.midiout->sent.clear();
    m.isMIDIPlaying = true;
}
inline void play(GameManager &m, double seconds) { for (int i = 0; i < std::lround(seconds / 0.004); i++) m.advance(0.004); }

inline void press(GameManager &m, int note) { m.midiin->queue.push_back({144, (unsigned char)note, 80}); m.readMIDIin(); }
inline void release(GameManager &m, int note) { m.midiin->queue.push_back({128, (unsigned char)note, 0}); m.readMIDIin(); }

inline bool isNoteOn(const MidiMsg &m) { return m.size() == 3 && (m[0] & 0xf0) == 0x90 && m[2] > 0; }
inline bool isNoteOff(const MidiMsg &m) { return m.size() == 3 && ((m[0] & 0xf0) == 0x80 || ((m[0] & 0xf0) == 0x90 && m[2] == 0)); }

// Number of "note on" sent for each pitch
inline std::map<int, int> notesOn(const std::vector<MidiMsg> &sent)
{
    std::map<int, int> count;
    for (const MidiMsg &m : sent) if (isNoteOn(m)) count[m[1]]++;
    return count;
}

// Notes that a synthesizer would still be playing after receiving these messages
inline std::set<int> sounding(const std::vector<MidiMsg> &sent)
{
    std::set<int> notes;
    for (const MidiMsg &m : sent)
    {
        const int channel = m[0] & 0x0f;
        if (isNoteOn(m)) notes.insert(channel * 128 + m[1]);
        if (isNoteOff(m)) notes.erase(channel * 128 + m[1]);
        if (m.size() == 3 && (m[0] & 0xf0) == 0xb0 && m[1] == 123)
            for (int n = 0; n < 128; n++) notes.erase(channel * 128 + n);
    }
    return notes;
}

#endif
