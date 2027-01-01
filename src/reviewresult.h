// What the Review mode found, note by note. No Qt, no color, no position: each view draws it in its own way.

#ifndef REVIEWRESULT_H
#define REVIEWRESULT_H

#include <cmath>
#include <memory>
#include <vector>

// A note of the player, from a MIDI keyboard or from a sound
struct PlayedNote
{
    double time = 0;        // estimated attack, in seconds of the song
    double end = NAN;       // in seconds of the song, NAN if unknown
    int pitch = 0;          // MIDI number that sounds (the transposition is included)
    float level = -1;       // 0 to 127, -1 if unknown
    float confidence = 1;   // 0 to 1, 1 for MIDI
    double speed = 1;       // of the song at the attack: real seconds = seconds of the song / speed
};

enum class NoteKind
{
    Correct,    // expected and played
    WrongPitch, // expected and played, with another pitch
    Missed,     // expected only
    Uncertain,  // expected, but the sound was not clear enough: neither right nor wrong
    Extra       // played only
};

struct NoteResult
{
    NoteKind kind = NoteKind::Correct;
    int expected = -1;    // index in GameManager::songNotes, -1 for Extra
    int played = -1;      // index in Review::played, -1 for Missed, possibly -1 for Uncertain
    double timing = NAN;  // in real seconds, positive if late, NAN if it has no meaning
    double trend = NAN;   // part of timing shared with the neighbouring notes, in real seconds
    double level = NAN;   // relative volume, positive if too loud, NAN if it cannot be compared
};

// Real seconds. Up to ON_TIME the note is on time, beyond CLEARLY_OFF the difference is clear
constexpr double ON_TIME = 0.05, CLEARLY_OFF = 0.1;

// NoteResult::level, like the velocities
constexpr double BALANCED = 15, CLEARLY_UNBALANCED = 30;

struct Review
{
    std::vector<PlayedNote> played;  // by time
    std::vector<NoteResult> results; // at most one for each expected note
};

// Shared and never modified, like SharedNotes: a new review is a new pointer. Null if there is none
using SharedReview = std::shared_ptr<const Review>;

#endif // REVIEWRESULT_H
