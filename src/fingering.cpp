#include "fingering.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

static const double SAME_TIME = 0.03; // seconds: closer notes of a track are a chord
static const int HAND = 4; // frets under the fingers without moving the hand
static const size_t MAX_CHOICES = 60; // kept for each chord

namespace {
// A way to play a chord: the hand covers the frets hand ... hand + HAND - 1
struct Choice
{
    std::vector<Place> places; // of each note of the chord
    int hand;
    double effort;
    double total = 0; // with the best way to play what is before
    int previous = -1;
};
}

static double effort(const std::vector<Place> &places, int hand)
{
    double sum = 0.05 * hand; // the low frets are easier to find
    for (const Place &place : places)
        if (place.fret > 0) sum += 0.02 * place.string + 3. * std::max(0, place.fret - (hand + HAND - 1)); // stretched hand
    return sum;
}

// All the ways to play the chord, one string for each note
static void addChoices(const std::vector<int> &pitches, const std::vector<int> &tuning, int maxFret, std::vector<Place> &places, std::vector<Choice> &choices)
{
    if (places.size() == pitches.size())
    {
        int lowest = maxFret + 1, highest = 0;
        for (const Place &place : places) if (place.fret > 0) { lowest = std::min(lowest, place.fret); highest = std::max(highest, place.fret); }
        const int last = std::max(1, maxFret - HAND + 1);
        if (highest == 0) // open strings: the hand can be anywhere
        {
            for (int hand = 1; hand <= last; hand++) choices.push_back({places, hand, effort(places, hand)});
            return;
        }
        if (highest - lowest > HAND) return;
        for (int hand = std::clamp(highest - HAND + 1, 1, lowest); hand <= lowest; hand++) choices.push_back({places, hand, effort(places, hand)});
        return;
    }
    const int pitch = pitches[places.size()];
    for (int string = 0; string < int(tuning.size()); string++)
    {
        const int fret = pitch - tuning[string];
        if (fret < 0 || fret > maxFret) continue;
        if (std::any_of(places.begin(), places.end(), [string](const Place &place) { return place.string == string; })) continue;
        places.push_back({string, fret});
        addChoices(pitches, tuning, maxFret, places, choices);
        places.pop_back();
    }
}

static std::vector<Choice> choicesFor(const std::vector<int> &pitches, const std::vector<int> &tuning, int maxFret)
{
    std::vector<Choice> choices;
    std::vector<Place> places;
    if (pitches.size() <= tuning.size()) addChoices(pitches, tuning, maxFret, places, choices);
    if (choices.size() > MAX_CHOICES)
    {
        std::stable_sort(choices.begin(), choices.end(), [](const Choice &a, const Choice &b) { return a.effort < b.effort; });
        choices.resize(MAX_CHOICES);
    }
    return choices;
}

static void placeTrack(const SongNotes &notes, std::vector<int> indexes, const std::vector<int> &tuning, int maxFret, int transpose, std::vector<Place> &places)
{
    const auto isPlayable = [&](int index) {
        const int pitch = notes[index].transposed(transpose);
        return std::any_of(tuning.begin(), tuning.end(), [&](int open) { return pitch >= open && pitch <= open + maxFret; });
    };
    indexes.erase(std::remove_if(indexes.begin(), indexes.end(), [&](int index) { return !isPlayable(index); }), indexes.end());
    std::stable_sort(indexes.begin(), indexes.end(), [&](int a, int b) { return notes[a].start < notes[b].start; });

    std::vector<std::vector<int>> chords; // indexes of the notes
    std::vector<std::vector<Choice>> steps;
    std::vector<std::pair<int, int>> unisons; // a note, and the one of the same chord with the same pitch
    for (size_t i = 0; i < indexes.size();)
    {
        std::vector<int> chord, pitches;
        const double start = notes[indexes[i]].start;
        for (; i < indexes.size() && notes[indexes[i]].start - start < SAME_TIME; i++)
        {
            const int pitch = notes[indexes[i]].transposed(transpose);
            const auto same = std::find(pitches.begin(), pitches.end(), pitch);
            if (same != pitches.end()) { unisons.push_back({indexes[i], chord[same - pitches.begin()]}); continue; }
            chord.push_back(indexes[i]);
            pitches.push_back(pitch);
        }
        std::vector<Choice> choices = choicesFor(pitches, tuning, maxFret);
        while (choices.empty() && pitches.size() > 1) // impossible chord: keep what can be played, from its first notes
        {
            chord.pop_back();
            pitches.pop_back();
            choices = choicesFor(pitches, tuning, maxFret);
        }

        // the easiest way to come to each choice
        for (Choice &choice : choices)
        {
            choice.total = choice.effort;
            if (steps.empty()) continue;
            double best = std::numeric_limits<double>::max();
            const std::vector<Choice> &before = steps.back();
            for (int j = 0; j < int(before.size()); j++)
            {
                const double total = before[j].total + std::abs(before[j].hand - choice.hand);
                if (total < best) { best = total; choice.previous = j; }
            }
            choice.total += best;
        }
        chords.push_back(chord);
        steps.push_back(std::move(choices));
    }
    if (steps.empty()) return;

    const auto easier = [](const Choice &a, const Choice &b) { return a.total < b.total; };
    int choice = int(std::min_element(steps.back().begin(), steps.back().end(), easier) - steps.back().begin());
    for (int step = int(steps.size()) - 1; step >= 0; step--)
    {
        for (size_t i = 0; i < chords[step].size(); i++) places[chords[step][i]] = steps[step][choice].places[i];
        choice = steps[step][choice].previous;
    }
    for (const auto &[note, other] : unisons) places[note] = places[other];
}

std::vector<Place> findPlaces(const SongNotes &notes, const std::vector<int> &tuning, int maxFret, int transpose, int track)
{
    std::map<int, std::vector<int>> tracks;
    for (size_t i = 0; i < notes.size(); i++)
        if ((track == -1 || notes[i].track == track) && !notes[i].isPercussion()) tracks[notes[i].track].push_back(int(i));

    std::vector<Place> places(notes.size());
    for (const auto &[number, indexes] : tracks) placeTrack(notes, indexes, tuning, maxFret, transpose, places);
    return places;
}

Place closestPlace(int pitch, const std::vector<int> &tuning, int maxFret, Place hand)
{
    Place best;
    double shortest = std::numeric_limits<double>::max();
    for (int string = 0; string < int(tuning.size()); string++)
    {
        const int fret = pitch - tuning[string];
        if (fret < 0 || fret > maxFret) continue;
        const double distance = hand.isValid() ? std::abs(fret - hand.fret) + 0.1 * std::abs(string - hand.string) : fret;
        if (distance < shortest) { shortest = distance; best = {string, fret}; }
    }
    return best;
}
