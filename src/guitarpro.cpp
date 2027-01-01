#include "guitarpro.h"
#include "guitarproscore.h"
#include "songnotes.h"
#include "MIDIFile/include/MidiFile.h"

#include <algorithm>
#include <bit>
#include <cmath>

static const int ticksPerQuarter = 960;
static const size_t maxPlayedBars = 20000; // a damaged file could repeat forever

int GuitarPro::velocityOf(int dynamic) { return std::clamp(16 * dynamic - 1, 1, 127); }

// An ending lasts until the end of the repeat, even if it is only written on its first bar
static std::vector<unsigned> endingsOf(const std::vector<GuitarPro::Bar> &bars)
{
    std::vector<unsigned> endings;
    unsigned current = 0;
    for (const GuitarPro::Bar &bar : bars)
    {
        if (bar.endings || bar.isRepeatStart) current = bar.endings;
        endings.push_back(current);
        if (bar.plays > 0) current = 0;
    }
    return endings;
}

// How many times the repeat that starts at this bar is played, according to its endings
static int playsOfEndings(const std::vector<GuitarPro::Bar> &bars, int start)
{
    unsigned all = 0;
    for (int i = start; i < int(bars.size()); i++)
    {
        if (i > start && (bars[i].isRepeatStart || (bars[i - 1].plays > 0 && !bars[i].endings))) break;
        all |= bars[i].endings;
    }
    return std::bit_width(all);
}

std::vector<int> GuitarPro::playedBars(const std::vector<Bar> &bars)
{
    const std::vector<unsigned> endings = endingsOf(bars);
    std::vector<int> order;
    int start = 0, pass = 1;
    for (int i = 0; i < int(bars.size()) && order.size() < maxPlayedBars; i++)
    {
        const bool isAfterRepeat = i > 0 && bars[i - 1].plays > 0 && !bars[i].endings;
        if (i != start && (bars[i].isRepeatStart || isAfterRepeat)) { start = i; pass = 1; }
        if (endings[i] && !(endings[i] >> (pass - 1) & 1)) continue;
        order.push_back(i);
        if (bars[i].plays > 0 && pass < std::min(32, std::max(bars[i].plays, playsOfEndings(bars, start)))) { pass++; i = start - 1; }
    }
    return order;
}

static int toTicks(double quarters) { return int(std::lround(quarters * ticksPerQuarter)); }

void GuitarPro::write(const Score &score, smf::MidiFile &midifile)
{
    midifile.clear();
    midifile.setTicksPerQuarterNote(ticksPerQuarter);
    midifile.addTracks(int(score.tracks.size())); // the first one is for the tempo

    const std::vector<int> order = playedBars(score.bars);
    std::vector<double> tempoAtStart; // of each bar, as it is written
    double tempo = score.tempo;
    for (const GuitarPro::Bar &bar : score.bars)
    {
        tempoAtStart.push_back(tempo);
        if (!bar.tempos.empty()) tempo = bar.tempos.rbegin()->second;
    }

    double time = 0, currentTempo = 0;
    int beats = 0, beatValue = 0;
    const auto setTempo = [&](double at, double value) {
        if (value == currentTempo || value < 1 || value > 1000) return;
        midifile.addTempo(0, toTicks(at), value);
        currentTempo = value;
    };
    std::vector<double> starts;
    for (int i : order)
    {
        const GuitarPro::Bar &bar = score.bars[i];
        starts.push_back(time);
        if (bar.beats != beats || bar.beatValue != beatValue)
            midifile.addTimeSignature(0, toTicks(time), beats = bar.beats, beatValue = bar.beatValue);
        if (bar.tempos.empty() || bar.tempos.begin()->first > 0) setTempo(time, tempoAtStart[i]);
        for (const auto &[position, value] : bar.tempos) setTempo(time + position, value);
        time += bar.length();
    }

    int nextChannel = 0;
    for (int t = 0; t < int(score.tracks.size()); t++)
    {
        const GuitarPro::Track &track = score.tracks[t];
        int channel = 9;
        if (!track.isPercussion)
        {
            channel = nextChannel;
            nextChannel = (nextChannel + 1) % 16;
            if (nextChannel == 9) nextChannel++;
            midifile.addPatchChange(t + 1, 0, channel, std::clamp(track.program, 0, 127));
        }
        if (!track.name.isEmpty()) midifile.addTrackName(t + 1, 0, track.name.toStdString());

        struct Played { double start, end; GuitarPro::Note note; };
        std::vector<Played> played;
        std::map<int, size_t> lastOfString;
        for (size_t i = 0; i < order.size(); i++)
        {
            if (order[i] >= int(track.bars.size())) continue;
            for (const GuitarPro::Beat &beat : track.bars[order[i]])
                for (const GuitarPro::Note &note : beat.notes)
                {
                    const double start = starts[i] + beat.start, end = start + beat.duration;
                    const auto last = lastOfString.find(note.string);
                    if (note.isTied)
                    {
                        if (last != lastOfString.end()) played[last->second].end = std::max(played[last->second].end, end);
                        continue;
                    }
                    lastOfString[note.string] = played.size();
                    played.push_back({start, end, note});
                }
        }
        for (const Played &each : played)
        {
            const GuitarPro::Note &note = each.note;
            const bool isOnString = !track.isPercussion && note.string >= 0 && note.string < int(track.tuning.size());
            const int pitch = isOnString ? track.tuning[note.string] + note.fret : track.isPercussion && note.pitch < 0 ? note.fret : note.pitch;
            if (pitch < 0 || pitch > 127) continue;
            const int start = toTicks(each.start), duration = std::max(toTicks(each.end) - start, 2);
            if (isOnString) addPlace(midifile, t + 1, start, pitch, note.string, int(track.tuning.size()), note.fret);
            midifile.addNoteOn(t + 1, start, channel, pitch, note.velocity);
            midifile.addNoteOff(t + 1, start + duration - std::clamp(duration / 8, 1, 30), channel, pitch, 0); // before the next note
        }
    }
    //MidiFile does not write their track in all the events that it adds, and needs it for the time analysis
    for (int i = 0; i < midifile.getTrackCount(); i++)
        for (int j = 0; j < midifile[i].getEventCount(); j++) midifile[i][j].track = i;
    midifile.sortTracks();
}

bool GuitarPro::isGuitarPro(const QByteArray &beginning)
{
    return beginning.mid(1).startsWith("FICHIER GUITAR PRO") || beginning.startsWith("BCFZ") || beginning.startsWith("BCFS") || beginning.startsWith("PK\x03\x04");
}

bool GuitarPro::read(const QByteArray &data, smf::MidiFile &midifile)
{
    try
    {
        const Score score = data.startsWith("PK") ? readXml(xmlOfArchive(data)) : data.startsWith("BCF") ? readXml(xmlOfContainer(data)) : readBinary(data);
        write(score, midifile);
        return true;
    }
    catch (const Error &)
    {
        midifile.clear();
        return false;
    }
}
