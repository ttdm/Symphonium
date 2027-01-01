// Where to play the notes on a neck. A MIDI file only gives their pitch, and most of them exist on several strings.

#ifndef FINGERING_H
#define FINGERING_H

#include <vector>

#include "songnotes.h"

struct Place
{
    int string = -1, fret = -1; // string 0 is the lowest, fret 0 is the open string
    bool isValid() const { return string >= 0; }
};

// One place for each note, with as few moves of the hand as possible. Not valid if the note cannot be played, or is a percussion.
// tuning: pitch of the open strings. Only the notes of this track are placed, -1 for all of them.
std::vector<Place> findPlaces(const SongNotes &notes, const std::vector<int> &tuning, int maxFret, int transpose = 0, int track = -1);

// The same, but the tuning and the places given by the file are kept, if they are for an instrument like this one
struct Fingering
{
    std::vector<int> tuning;
    std::vector<Place> places;
};
Fingering findFingering(const SongNotes &notes, const std::vector<int> &tuning, int maxFret, int transpose = 0, int track = -1);

// The place of a pitch that is the closest to another one
Place closestPlace(int pitch, const std::vector<int> &tuning, int maxFret, Place hand);

#endif // FINGERING_H
