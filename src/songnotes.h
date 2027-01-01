// The notes of a song, read once when it is loaded, for everything that has to show or compare them.

#ifndef SONGNOTES_H
#define SONGNOTES_H

#include <memory>
#include <vector>

namespace smf { class MidiFile; }

struct SongNote
{
    int track;
    int pitch;         // MIDI number, before the transposition
    double start, end; // in seconds
    int channel = 0;   // 0 to 15
    int velocity = 64; // 1 to 127

    // Only if the file gives them, like Guitar Pro. Otherwise findPlaces() chooses them.
    int string = -1, fret = -1; // string 0 is the lowest
    int stringCount = 0;        // of the instrument of the track

    bool isPercussion() const { return channel == 9; }
    int transposed(int semitones) const { return isPercussion() ? pitch : pitch + semitones; } // like GameManager::transposed()
};

using SongNotes = std::vector<SongNote>; // track by track, in the order of the file

// Shared and never modified: a new song is a new pointer, so what is computed from the notes can be kept with it
using SharedNotes = std::shared_ptr<const SongNotes>;

// doTimeAnalysis() and linkNotePairs() must have been called
SharedNotes readNotes(smf::MidiFile &midifile);

// Write in the MIDI file where a note is played, for readNotes(). Other software ignores it.
void addPlace(smf::MidiFile &midifile, int track, int tick, int pitch, int string, int stringCount, int fret);

// The first track with one of these General MIDI sounds (from 0), -1 if there is none
int findTrack(smf::MidiFile &midifile, int firstProgram, int lastProgram);

#endif // SONGNOTES_H
