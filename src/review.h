// Review mode: compares what was played with the song, note by note, then sums it up.
// No Qt, no drawing, and nothing about the instrument: a keyboard, a bass or a microphone are the same here.

#ifndef REVIEW_H
#define REVIEW_H

#include "reviewresult.h"
#include "songnotes.h"

#include <cstddef>
#include <functional>

// What was played in one go: a jump, a turn of the loop, another track or another transposition starts a new take.
// A pause does not, as the times are those of the song.
struct Take
{
    SharedNotes notes;      // of the whole song
    int transpose = 0;      // in semitones
    int track = -1;         // index in the MIDI file, like SongNote::track, -1 for all of them
    double begin = -INFINITY, end = INFINITY; // only the notes that start between them were expected, in seconds of the song
    bool isInterrupted = false; // stopped by the player at "end": the last notes may have had no time to be played
    std::vector<PlayedNote> played; // in any order, with the known latencies already removed
};

// Percussion is expected only if its track is chosen, like in the Learn mode.
// A played note without result is not a mistake: outside of the take, for another track, or too unclear.
SharedReview reviewTake(const Take &take);

// The same review as if the player had been "offset" real seconds earlier
SharedReview removeOffset(const Review &review, double offset);

// The track that an extra note looks like, among the notes that were expected. -1 if there is none
int closestTrack(const PlayedNote &played, const SongNotes &notes, int transpose, const std::function<bool(std::size_t)> &wasExpected);

struct ReviewSummary
{
    struct Bar { double time; int number; }; // start of a measure, in seconds of the song

    // Notes in unison count once, as they need a single key press
    int expected = 0, correct = 0, wrongPitch = 0, missed = 0, uncertain = 0, extra = 0;
    int onTime = 0;          // correct, and within ON_TIME
    int octaves = 0;         // everything was played this number of octaves higher (or lower if negative)

    double offset = NAN;     // usual difference in real seconds, positive if late. A part of it may come from the devices
    double regularity = NAN; // spread around the difference of the moment, in real seconds, like a standard deviation

    bool hasLevels = false;  // false if the song or the player has no usable volumes
    double dynamics = NAN;   // 1: same contrasts as the song, 0: everything at the same volume

    struct Part { int track; double offset, level; }; // medians, same units as in NoteResult
    std::vector<Part> parts; // empty if there is only one track

    struct Passage
    {
        double begin, end;      // in seconds of the song
        int firstBar, lastBar;  // their numbers, -1 if the song has no measures
        int notes, wrongPitch, missed, extra;
        double spread;          // mean distance to the difference of the moment, in real seconds
        double difficulty;      // from 0 to 1, to compare passages
    };
    std::vector<Passage> passages; // to work on, 3 at most, the one that needs it the most first
};

// "review" must come from reviewTake(take). Without bars, the passages are slices of 4 seconds.
ReviewSummary summarize(const Take &take, const Review &review, const std::vector<ReviewSummary::Bar> &bars = {});

#endif // REVIEW_H
