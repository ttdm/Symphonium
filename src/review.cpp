#include "review.h"

#include <algorithm>
#include <cstdlib>
#include <iterator>
#include <map>

// In real seconds
static const double WINDOW = 0.3;          // between a note and the press that plays it, around the difference of the moment...
static const double MAX_WINDOW = 1;        // ...more if the notes are far apart: a beginner who plays slowly hesitates longer
static const double WRONG_WINDOW = 0.4;    // for another pitch, compared to these windows
static const double MAX_OFFSET = 6;        // how late or early the player can be followed: some measures, to play them again
static const double OFFSET_BIN = 0.02;
static const double BOUND_MARGIN = 0.1;    // around the take
// In seconds of the song
static const double SAME_NOTE = 0.03;      // closer notes of the same pitch need a single key press, like in the Learn mode
static const double OFFSET_STEP = 0.5;
static const double TRILL_GAP = 0.15;      // longest time between two notes of a trill

static const double WINDOW_BY_GAP = 1;     // compared to the time between two notes
static const size_t TRILL_NOTES = 6;       // at least
static const double CLEAR = 0.5;           // confidence from which a note counts
static const int OCTAVE = 12;

static double quantile(std::vector<double> values, double ratio)
{
    if (values.empty()) return NAN;
    const size_t rank = std::min(values.size() - 1, size_t(ratio * values.size()));
    std::nth_element(values.begin(), values.begin() + rank, values.end());
    return values[rank];
}
static double median(const std::vector<double> &values) { return quantile(values, 0.5); }

namespace {

// One key press to do
struct Expected
{
    double time;
    int pitch;              // transposed
    int track, velocity;
    std::vector<int> notes; // indexes in the song, several if they are in unison
    int trill = -1;         // number of the trill it belongs to
    double gap = 0;         // usual time between the notes around, in seconds of the song
};

enum class Label { None, Matched, WrongPitch, Extra, InTrill };

struct Alignment
{
    std::vector<int> expectedOf, playedOf; // -1 if there is none
    std::vector<double> offsets;           // for each played note, in real seconds
    int matched = 0;
};

}

static double speedOf(const PlayedNote &note) { return note.speed > 0 ? note.speed : 1; }
static double realDelay(const PlayedNote &played, const Expected &expected) { return (played.time - expected.time) / speedOf(played); }
static double windowFor(const Expected &expected, double speed) { return std::clamp(WINDOW_BY_GAP * expected.gap / speed, WINDOW, MAX_WINDOW); }
static bool isPitch(int pitch) { return pitch >= 0 && pitch <= 127; }

static bool isInTrack(const Take &take, const SongNote &note)
{
    return take.track == -1 ? !note.isPercussion() : note.track == take.track;
}

static std::vector<Expected> keyPresses(const Take &take, bool ofTheOtherTracks = false)
{
    std::vector<Expected> all, presses;
    if (!take.notes) return presses;
    for (size_t i = 0; i < take.notes->size(); i++)
    {
        const SongNote &note = (*take.notes)[i];
        const int pitch = note.transposed(take.transpose);
        if (!isPitch(pitch) || isInTrack(take, note) == ofTheOtherTracks) continue;
        if (ofTheOtherTracks ? note.isPercussion() : note.start < take.begin || note.start > take.end) continue;
        all.push_back({note.start, pitch, note.track, note.velocity, {int(i)}});
    }
    std::stable_sort(all.begin(), all.end(), [](const Expected &a, const Expected &b) { return a.time < b.time; });

    std::map<int, size_t> last; // by pitch
    for (const Expected &one : all)
    {
        const auto previous = last.find(one.pitch);
        if (previous != last.end() && one.time - presses[previous->second].time < SAME_NOTE)
        {
            Expected &press = presses[previous->second];
            press.notes.push_back(one.notes.front());
            press.velocity = std::max(press.velocity, one.velocity);
            continue;
        }
        last[one.pitch] = presses.size();
        presses.push_back(one);
    }
    return presses;
}

// A trill is judged as a whole: nobody plays exactly the number of notes of the file.
// Another voice of the same track can play at the same time, so each pair of neighbouring pitches is followed.
static void findTrills(std::vector<Expected> &expected)
{
    std::map<std::pair<int, int>, std::vector<int>> byPitch; // by track and pitch
    for (size_t i = 0; i < expected.size(); i++) byPitch[{expected[i].track, expected[i].pitch}].push_back(int(i));

    int trill = 0;
    for (const auto &low : byPitch) for (int interval : {1, 2})
    {
        const auto high = byPitch.find({low.first.first, low.first.second + interval});
        if (high == byPitch.end()) continue;
        std::vector<int> both, run;
        std::merge(low.second.begin(), low.second.end(), high->second.begin(), high->second.end(), std::back_inserter(both));
        const auto close = [&]() {
            if (run.size() >= TRILL_NOTES)
            {
                for (int i : run) if (expected[i].trill == -1) expected[i].trill = trill;
                trill++;
            }
            run.clear();
        };
        for (int i : both)
        {
            if (!run.empty() && (expected[i].pitch == expected[run.back()].pitch || expected[i].time - expected[run.back()].time > TRILL_GAP)) close();
            run.push_back(i);
        }
        close();
    }
}

static void findGaps(std::vector<Expected> &expected)
{
    std::vector<double> starts; //of the chords
    for (const Expected &note : expected) if (starts.empty() || note.time - starts.back() >= SAME_NOTE) starts.push_back(note.time);
    size_t chord = 0;
    for (Expected &note : expected)
    {
        while (chord + 1 < starts.size() && starts[chord+1] <= note.time) chord++;
        std::vector<double> gaps;
        for (size_t i = chord < 4 ? 0 : chord - 4; i + 1 < starts.size() && i < chord + 4; i++) gaps.push_back(starts[i+1] - starts[i]);
        if (!gaps.empty()) note.gap = median(gaps);
    }
}

static bool isInBounds(const Take &take, double time) { return time >= take.begin - BOUND_MARGIN && time <= take.end + BOUND_MARGIN; }

// How late the player is along the song: the differences that explain the most notes around each time, without changing too often.
// Without it, a player who is late by one note seems to play only wrong notes.
static std::vector<double> followOffset(const Take &take, const std::vector<std::vector<int>> &byPitch, const std::vector<Expected> &expected,
                                        const std::vector<PlayedNote> &played)
{
    std::vector<double> offsets(played.size(), 0);
    double first = INFINITY, last = -INFINITY;
    for (const PlayedNote &note : played)
    {
        if (!isInBounds(take, note.time) || byPitch[note.pitch].empty()) continue;
        first = std::min(first, note.time);
        last = std::max(last, note.time);
    }
    if (expected.empty()) return offsets;
    first = std::max(first, expected.front().time - 60); // not far from the song, whatever is played
    last = std::min(last, expected.back().time + 60);
    if (first > last) return offsets;

    const int zero = int(std::lround(MAX_OFFSET / OFFSET_BIN)), bins = 2 * zero + 1;
    const int steps = int((last - first) / OFFSET_STEP) + 1;
    std::vector<std::vector<float>> votes(steps, std::vector<float>(bins, 0));
    std::vector<float> ofNote(bins);
    for (const PlayedNote &note : played)
    {
        if (!isInBounds(take, note.time) || note.time < first || note.time > last) continue;
        std::fill(ofNote.begin(), ofNote.end(), 0.f);
        const double reach = (MAX_OFFSET + 0.2) * speedOf(note);
        const std::vector<int> &same = byPitch[note.pitch];
        auto it = std::lower_bound(same.begin(), same.end(), note.time - reach, [&](int i, double time) { return expected[i].time < time; });
        for (; it != same.end() && expected[*it].time <= note.time + reach; ++it)
        {
            const double bin = realDelay(note, expected[*it]) / OFFSET_BIN + zero;
            for (int b = std::max(0, int(bin) - 8); b <= std::min(bins - 1, int(bin) + 8); b++)
                ofNote[b] = std::max(ofNote[b], float(std::exp(-0.5 * (b - bin) * (b - bin) / 6.25) * note.confidence)); // 50 ms wide
        }
        const int center = int((note.time - first) / OFFSET_STEP);
        for (int step = std::max(0, center - 4); step <= std::min(steps - 1, center + 4); step++)
        {
            const float weight = std::exp(-0.5f * (step - center) * (step - center) / 4.f);
            for (int b = 0; b < bins; b++) votes[step][b] += weight * ofNote[b];
        }
    }

    // Best path. Any change costs at most "jump", and being far from zero costs a little
    const float change = 0.15f, jump = 6.f, distance = 0.02f;
    std::vector<std::vector<int>> from(steps, std::vector<int>(bins));
    std::vector<float> best(bins);
    for (int b = 0; b < bins; b++) best[b] = votes[0][b] - distance * std::abs(b - zero);
    for (int step = 1; step < steps; step++)
    {
        const int top = int(std::max_element(best.begin(), best.end()) - best.begin());
        const float afterJump = best[top] - jump;
        std::vector<int> &origin = from[step];
        for (int b = 0; b < bins; b++)
        {
            origin[b] = b;
            if (afterJump > best[b]) { best[b] = afterJump; origin[b] = top; }
        }
        for (int b = 1; b < bins; b++) if (best[b-1] - change > best[b]) { best[b] = best[b-1] - change; origin[b] = origin[b-1]; }
        for (int b = bins - 2; b >= 0; b--) if (best[b+1] - change > best[b]) { best[b] = best[b+1] - change; origin[b] = origin[b+1]; }
        for (int b = 0; b < bins; b++) best[b] += votes[step][b] - distance * std::abs(b - zero);
    }
    std::vector<int> path(steps);
    path[steps-1] = int(std::max_element(best.begin(), best.end()) - best.begin());
    for (int step = steps - 1; step > 0; step--) path[step-1] = from[step][path[step]];

    for (size_t i = 0; i < played.size(); i++)
    {
        const double position = std::clamp((played[i].time - first) / OFFSET_STEP, 0., double(steps - 1));
        const int before = int(position), after = std::min(before + 1, steps - 1);
        const double ratio = position - before;
        offsets[i] = ((1 - ratio) * path[before] + ratio * path[after] - zero) * OFFSET_BIN;
    }
    return offsets;
}

// Notes of one pitch: the pairs, in order, with the smallest differences and the fewest notes left alone
static void alignPitch(const std::vector<int> &song, const std::vector<int> &player, const std::vector<Expected> &expected,
                       const std::vector<PlayedNote> &played, Alignment &alignment)
{
    const size_t m = song.size(), n = player.size();
    if (m == 0 || n == 0) return;
    enum Choice : char { SkipExpected, SkipPlayed, Pair };
    std::vector<float> costs((m + 1) * (n + 1), 0);
    std::vector<Choice> choices((m + 1) * (n + 1), SkipExpected);
    const auto at = [n](size_t i, size_t j) { return i * (n + 1) + j; };
    const float alone = 0.5f;

    for (size_t i = 1; i <= m; i++) costs[at(i, 0)] = i * alone;
    for (size_t j = 1; j <= n; j++)
    {
        costs[at(0, j)] = costs[at(0, j-1)] + alone * played[player[j-1]].confidence;
        choices[at(0, j)] = SkipPlayed;
    }
    for (size_t i = 1; i <= m; i++) for (size_t j = 1; j <= n; j++)
    {
        const PlayedNote &note = played[player[j-1]];
        float cost = costs[at(i-1, j)] + alone;
        Choice choice = SkipExpected;
        const float skipPlayed = costs[at(i, j-1)] + alone * note.confidence;
        if (skipPlayed < cost) { cost = skipPlayed; choice = SkipPlayed; }
        const double distance = std::abs(realDelay(note, expected[song[i-1]]) - alignment.offsets[player[j-1]]) / windowFor(expected[song[i-1]], speedOf(note));
        if (distance < 1)
        {
            const float pair = costs[at(i-1, j-1)] + float(distance) * 0.9f * (0.5f + 0.5f * note.confidence);
            if (pair < cost) { cost = pair; choice = Pair; }
        }
        costs[at(i, j)] = cost;
        choices[at(i, j)] = choice;
    }
    for (size_t i = m, j = n; i > 0 || j > 0;)
    {
        const Choice choice = choices[at(i, j)];
        if (choice != SkipPlayed) i--;
        if (choice != SkipExpected) j--;
        if (choice != Pair) continue;
        alignment.expectedOf[player[j]] = song[i];
        alignment.playedOf[song[i]] = player[j];
        alignment.matched++;
    }
}

static Alignment align(const Take &take, const std::vector<Expected> &expected, const std::vector<PlayedNote> &played)
{
    Alignment alignment;
    alignment.expectedOf.assign(played.size(), -1);
    alignment.playedOf.assign(expected.size(), -1);
    std::vector<std::vector<int>> song(128), player(128);
    for (size_t i = 0; i < expected.size(); i++) song[expected[i].pitch].push_back(int(i));
    for (size_t i = 0; i < played.size(); i++) player[played[i].pitch].push_back(int(i));
    alignment.offsets = followOffset(take, song, expected, played);
    for (int pitch = 0; pitch < 128; pitch++) alignPitch(song[pitch], player[pitch], expected, played, alignment);
    return alignment;
}

// When almost nothing matches, the player may be in another octave: small keyboard, guitar...
static Alignment alignInAnyOctave(const Take &take, const std::vector<Expected> &expected, std::vector<PlayedNote> &played)
{
    Alignment best = align(take, expected, played);
    if (played.size() < 8 || best.matched * 2 >= int(played.size())) return best;
    const std::vector<PlayedNote> original = played;
    for (int shift : {-OCTAVE, OCTAVE, -2 * OCTAVE, 2 * OCTAVE})
    {
        std::vector<PlayedNote> shifted = original;
        if (std::any_of(shifted.begin(), shifted.end(), [&](const PlayedNote &note) { return !isPitch(note.pitch + shift); })) continue;
        for (PlayedNote &note : shifted) note.pitch += shift;
        Alignment alignment = align(take, expected, shifted);
        if (alignment.matched * 2 < int(played.size()) || alignment.matched * 2 <= best.matched * 3) continue;
        best = std::move(alignment);
        played = std::move(shifted);
    }
    return best;
}

// Indexes of the notes whose window, multiplied by a ratio, contains this time. "expected" must be sorted
template <class Function> static void forNotesAround(const std::vector<Expected> &expected, double time, double speed, double ratio, Function function)
{
    const double reach = MAX_WINDOW * ratio * speed;
    auto it = std::lower_bound(expected.begin(), expected.end(), time - reach, [](const Expected &note, double t) { return note.time < t; });
    for (; it != expected.end() && it->time <= time + reach; ++it)
        if (std::abs(it->time - time) <= windowFor(*it, speed) * ratio * speed) function(int(it - expected.begin()));
}

// Is it a note of a trill, among those that are around ? Returns its number, -1 if it is not
static int trillAround(const std::vector<Expected> &expected, const PlayedNote &note, double offset)
{
    int trill = -1;
    const double speed = speedOf(note);
    forNotesAround(expected, note.time - offset * speed, speed, 1, [&](int i) {
        const int number = expected[i].trill;
        if (number == -1) return;
        for (int j = std::max(0, i - 16); j < std::min(int(expected.size()), i + 17); j++) // both pitches are close to each other
            if (expected[j].trill == number && expected[j].pitch == note.pitch) trill = number;
    });
    return trill;
}

static void setTrends(std::vector<NoteResult> &results, const std::vector<double> &offsets)
{
    // The offset is followed by steps: the median of the 15 notes around is more precise
    std::vector<NoteResult *> timed;
    for (NoteResult &result : results) if (!std::isnan(result.timing)) timed.push_back(&result);
    std::stable_sort(timed.begin(), timed.end(), [](const NoteResult *a, const NoteResult *b) { return a->played < b->played; });
    const int count = int(timed.size());
    for (int i = 0; i < count; i++)
    {
        std::vector<double> around;
        for (int j = std::max(0, i - 7); j <= std::min(count - 1, i + 7); j++)
            if (std::abs(offsets[timed[j]->played] - offsets[timed[i]->played]) < 0.1) around.push_back(timed[j]->timing);
        timed[i]->trend = median(around);
    }
}

namespace { struct Levels { bool isValid = false; double song = 0, player = 0, slope = 1; }; }

// The same velocity does not sound the same on two keyboards, and many files have a single one: only the contrasts are compared
static Levels compareLevels(const std::vector<std::pair<double, double>> &pairs) // song, player
{
    Levels levels;
    std::vector<double> song, player;
    for (const auto &pair : pairs) { song.push_back(pair.first); player.push_back(pair.second); }
    if (pairs.size() < 20 || quantile(song, 0.9) - quantile(song, 0.1) < 10) return levels;
    levels.isValid = true;
    levels.song = median(song);
    levels.player = median(player);
    double both = 0, square = 0;
    for (const auto &pair : pairs)
    {
        both += (pair.first - levels.song) * (pair.second - levels.player);
        square += (pair.first - levels.song) * (pair.first - levels.song);
    }
    levels.slope = both / square;
    return levels;
}

static std::vector<std::pair<double, double>> levelPairs(const std::vector<Expected> &expected, const std::map<int, const NoteResult *> &resultOf, const std::vector<PlayedNote> &played)
{
    std::vector<std::pair<double, double>> pairs;
    for (const Expected &press : expected)
    {
        const auto found = resultOf.find(press.notes.front());
        if (found == resultOf.end()) continue;
        const NoteResult &result = *found->second;
        if (press.trill == -1 && result.kind == NoteKind::Correct && played[result.played].level >= 0) pairs.push_back({press.velocity, played[result.played].level});
    }
    return pairs;
}

static std::map<int, const NoteResult *> byExpected(const std::vector<NoteResult> &results)
{
    std::map<int, const NoteResult *> map;
    for (const NoteResult &result : results) if (result.expected != -1) map[result.expected] = &result;
    return map;
}

SharedReview reviewTake(const Take &take)
{
    auto review = std::make_shared<Review>();
    std::vector<PlayedNote> &played = review->played;
    for (const PlayedNote &note : take.played) if (isPitch(note.pitch) && std::isfinite(note.time)) played.push_back(note);
    std::stable_sort(played.begin(), played.end(), [](const PlayedNote &a, const PlayedNote &b) { return a.time < b.time; });

    std::vector<Expected> expected = keyPresses(take);
    findTrills(expected);
    findGaps(expected);
    std::vector<Expected> others;
    if (take.track != -1) others = keyPresses(take, true);
    findGaps(others);
    std::vector<PlayedNote> heard = played; // maybe in another octave
    Alignment alignment = alignInAnyOctave(take, expected, heard);

    //what the notes that do not match are
    std::vector<Label> labels(heard.size(), Label::None);
    std::vector<bool> isUnclear(expected.size(), false);
    std::map<int, std::vector<int>> trillPlayed; //played notes of each trill
    for (size_t i = 0; i < heard.size(); i++)
    {
        const PlayedNote &note = heard[i];
        const double offset = alignment.offsets[i], speed = speedOf(note), time = note.time - offset * speed;
        if (alignment.expectedOf[i] != -1)
        {
            labels[i] = Label::Matched;
            const int trill = expected[alignment.expectedOf[i]].trill;
            if (trill != -1) trillPlayed[trill].push_back(int(i));
            continue;
        }
        if (!isInBounds(take, note.time)) continue;

        bool isOfAnotherTrack = false;
        forNotesAround(others, time, speed, 1, [&](int other) { isOfAnotherTrack |= others[other].pitch == note.pitch; });
        if (isOfAnotherTrack) continue;

        const int trill = trillAround(expected, note, offset);
        if (trill != -1)
        {
            labels[i] = Label::InTrill;
            trillPlayed[trill].push_back(int(i));
            continue;
        }

        //instead of a missed note, just next to it on the instrument, or an octave away: a frequent error when listening to a sound
        int closest = -1;
        double smallest = INFINITY;
        forNotesAround(expected, time, speed, WRONG_WINDOW, [&](int e) {
            const int interval = std::abs(expected[e].pitch - note.pitch);
            if (alignment.playedOf[e] != -1 || expected[e].trill != -1 || (interval > 3 && interval != OCTAVE)) return;
            const double distance = std::abs(expected[e].time - time) / speed / (windowFor(expected[e], speed) * WRONG_WINDOW) + interval / 6.;
            if (distance < smallest) { smallest = distance; closest = e; }
        });
        const bool isClear = note.confidence >= CLEAR;
        if (closest == -1) { if (isClear) labels[i] = Label::Extra; continue; }
        alignment.expectedOf[i] = closest;
        alignment.playedOf[closest] = int(i);
        labels[i] = Label::WrongPitch;
        const bool isOctave = std::abs(expected[closest].pitch - note.pitch) == OCTAVE;
        if (!isClear || (isOctave && note.confidence < 1)) isUnclear[closest] = true;
    }

    std::vector<NoteResult> &results = review->results;
    std::map<int, int> trillSize;
    for (const Expected &press : expected) if (press.trill != -1) trillSize[press.trill]++;
    double lastSpeed = 1;
    if (!heard.empty()) lastSpeed = speedOf(heard.back());
    for (size_t e = 0; e < expected.size(); e++)
    {
        NoteResult result;
        result.played = alignment.playedOf[e];
        if (expected[e].trill != -1)
        {
            //judged as a whole: a quarter of its notes is enough
            const std::vector<int> &notes = trillPlayed[expected[e].trill];
            if (int(notes.size()) * 4 >= trillSize[expected[e].trill])
            {
                result.kind = NoteKind::Correct;
                if (result.played == -1)
                    result.played = *std::min_element(notes.begin(), notes.end(), [&](int a, int b) {
                        return std::abs(heard[a].time - expected[e].time) < std::abs(heard[b].time - expected[e].time); });
            }
            else result = {NoteKind::Missed};
        }
        else if (result.played == -1) result.kind = NoteKind::Missed;
        else
        {
            const PlayedNote &note = heard[result.played];
            if (isUnclear[e] || note.confidence < CLEAR) result.kind = NoteKind::Uncertain;
            else
            {
                result.kind = labels[result.played] == Label::Matched ? NoteKind::Correct : NoteKind::WrongPitch;
                result.timing = realDelay(note, expected[e]);
            }
        }
        if (result.kind == NoteKind::Missed && take.isInterrupted && expected[e].time > take.end - windowFor(expected[e], lastSpeed) * lastSpeed) continue; //there was no time to play it
        result.expected = expected[e].notes.front();
        results.push_back(result);
    }
    setTrends(results, alignment.offsets);

    const auto pairs = levelPairs(expected, byExpected(results), played);
    const Levels levels = compareLevels(pairs);
    const double slope = std::clamp(levels.slope, 0.5, 1.5); //playing everything at the same volume has to be visible
    std::vector<NoteResult> twins;
    std::map<int, const Expected *> pressOf;
    for (const Expected &press : expected) pressOf[press.notes.front()] = &press;
    for (NoteResult &result : results)
    {
        const Expected &press = *pressOf[result.expected];
        if (levels.isValid && result.kind == NoteKind::Correct && press.trill == -1 && played[result.played].level >= 0)
            result.level = played[result.played].level - levels.player - slope * (press.velocity - levels.song);
        for (size_t i = 1; i < press.notes.size(); i++)
        {
            twins.push_back(result);
            twins.back().expected = press.notes[i];
        }
    }
    results.insert(results.end(), twins.begin(), twins.end());
    for (size_t i = 0; i < heard.size(); i++)
    {
        if (labels[i] != Label::Extra) continue;
        NoteResult result;
        result.kind = NoteKind::Extra;
        result.played = int(i);
        results.push_back(result);
    }
    const auto timeOf = [&](const NoteResult &result) { return result.expected != -1 ? (*take.notes)[result.expected].start : played[result.played].time; };
    std::stable_sort(results.begin(), results.end(), [&](const NoteResult &a, const NoteResult &b) { return timeOf(a) < timeOf(b); });
    return review;
}

static double mistakes(const NoteResult &result)
{
    switch (result.kind)
    {
        case NoteKind::Missed: case NoteKind::WrongPitch: return 1;
        case NoteKind::Extra: return 0.5;
        case NoteKind::Uncertain: return 0;
        case NoteKind::Correct: break;
    }
    return std::isnan(result.timing) ? 0 : std::min(std::abs(result.timing - result.trend) / 0.15, 1.);
}

static std::vector<ReviewSummary::Passage> findPassages(const std::vector<std::pair<double, const NoteResult *>> &results, const std::vector<ReviewSummary::Bar> &bars, double end)
{
    std::vector<ReviewSummary::Passage> slices;
    if (results.empty()) return slices;
    const auto add = [&](double begin, int number) {
        if (!slices.empty()) slices.back().end = begin;
        slices.push_back({begin, end, number, number, 0, 0, 0, 0, 0, 0});
    };
    for (const ReviewSummary::Bar &bar : bars) add(bar.time, bar.number);
    if (bars.empty()) for (double time = std::floor(results.front().first / 4) * 4; time < end; time += 4) add(time, -1);
    if (slices.empty()) return slices;

    std::vector<double> sums(slices.size(), 0);
    double total = 0;
    int count = 0;
    size_t slice = 0;
    for (const auto &[time, result] : results)
    {
        while (slice + 1 < slices.size() && time >= slices[slice].end - 0.02) slice++; //a note is often a bit before its measure
        ReviewSummary::Passage &passage = slices[slice];
        if (result->kind == NoteKind::Uncertain) continue;
        if (result->kind != NoteKind::Extra) passage.notes++;
        passage.missed += result->kind == NoteKind::Missed;
        passage.wrongPitch += result->kind == NoteKind::WrongPitch;
        passage.extra += result->kind == NoteKind::Extra;
        if (!std::isnan(result->timing)) passage.spread += std::abs(result->timing - result->trend);
        sums[slice] += mistakes(*result);
        total += mistakes(*result);
        count++;
    }
    if (count == 0) return {};

    //4 average notes are added to each measure: one mistake in a measure of 2 notes does not mean that it is difficult
    const double mean = total / count, limit = std::max(0.12, 1.5 * mean);
    std::vector<ReviewSummary::Passage> passages;
    size_t lastSlice = 0;
    int joined = 0;
    for (size_t i = 0; i < slices.size(); i++)
    {
        ReviewSummary::Passage &next = slices[i];
        next.difficulty = (sums[i] + 4 * mean) / (next.notes + next.extra + 4);
        if (next.difficulty < limit) continue;
        if (!passages.empty() && lastSlice + 1 == i && joined < 4)
        {
            ReviewSummary::Passage &passage = passages.back();
            passage.difficulty = (passage.difficulty * passage.notes + next.difficulty * next.notes) / std::max(1, passage.notes + next.notes);
            passage.end = next.end;
            passage.lastBar = next.lastBar;
            passage.notes += next.notes;
            passage.missed += next.missed;
            passage.wrongPitch += next.wrongPitch;
            passage.extra += next.extra;
            passage.spread += next.spread;
            joined++;
        }
        else { passages.push_back(next); joined = 1; }
        lastSlice = i;
    }
    for (ReviewSummary::Passage &passage : passages) passage.spread /= std::max(1, passage.notes - passage.missed);
    std::stable_sort(passages.begin(), passages.end(), [](const ReviewSummary::Passage &a, const ReviewSummary::Passage &b) {
        return a.difficulty * std::sqrt(a.notes) > b.difficulty * std::sqrt(b.notes); });
    if (passages.size() > 3) passages.resize(3);
    return passages;
}

int closestTrack(const PlayedNote &played, const SongNotes &notes, int transpose, const std::function<bool(std::size_t)> &wasExpected)
{
    int track = -1;
    double smallest = INFINITY;
    for (std::size_t i = 0; i < notes.size(); i++)
    {
        const double distance = std::abs(notes[i].start - played.time) * 20 + std::abs(notes[i].transposed(transpose) - played.pitch); // 50 ms are worth a semitone
        if (distance >= smallest || !wasExpected(i)) continue;
        smallest = distance;
        track = notes[i].track;
    }
    return track;
}

SharedReview removeOffset(const Review &review, double offset)
{
    auto moved = std::make_shared<Review>(review);
    for (PlayedNote &note : moved->played)
    {
        note.time -= offset * note.speed;
        note.end -= offset * note.speed;
    }
    for (NoteResult &result : moved->results)
    {
        result.timing -= offset;
        result.trend -= offset;
    }
    return moved;
}

ReviewSummary summarize(const Take &take, const Review &review, const std::vector<ReviewSummary::Bar> &bars)
{
    ReviewSummary summary;
    const std::vector<Expected> expected = keyPresses(take);
    const auto resultOf = byExpected(review.results);
    std::vector<std::pair<double, const NoteResult *>> results; //one for each key press, with its time in the song
    std::vector<double> timings, distances, intervals;
    struct Medians { std::vector<double> timings, levels; };
    std::map<int, Medians> parts;
    double end = 0;
    for (const Expected &press : expected)
    {
        const auto found = resultOf.find(press.notes.front());
        if (found == resultOf.end()) continue;
        const NoteResult &result = *found->second;
        results.push_back({press.time, &result});
        end = std::max(end, (*take.notes)[press.notes.front()].end);
        summary.expected++;
        summary.correct += result.kind == NoteKind::Correct;
        summary.wrongPitch += result.kind == NoteKind::WrongPitch;
        summary.missed += result.kind == NoteKind::Missed;
        summary.uncertain += result.kind == NoteKind::Uncertain;
        summary.onTime += result.kind == NoteKind::Correct && std::abs(result.timing) <= ON_TIME;
        if (result.kind == NoteKind::Correct && !std::isnan(result.timing)) intervals.push_back(review.played[result.played].pitch - press.pitch);
        Medians &part = parts[press.track];
        if (!std::isnan(result.timing))
        {
            timings.push_back(result.timing);
            distances.push_back(std::abs(result.timing - result.trend));
            part.timings.push_back(result.timing);
        }
        if (!std::isnan(result.level)) part.levels.push_back(result.level);
    }
    for (const NoteResult &result : review.results)
    {
        if (result.kind != NoteKind::Extra) continue;
        summary.extra++;
        results.push_back({review.played[result.played].time, &result});
        end = std::max(end, review.played[result.played].time);
    }
    std::stable_sort(results.begin(), results.end(), [](const auto &a, const auto &b) { return a.first < b.first; });

    summary.offset = median(timings);
    summary.regularity = 1.4826 * median(distances); //a few big mistakes do not change it
    if (!intervals.empty()) summary.octaves = int(median(intervals)) / OCTAVE;
    if (parts.size() > 1) for (const auto &part : parts) summary.parts.push_back({part.first, median(part.second.timings), median(part.second.levels)});

    std::vector<Expected> withTrills = expected;
    findTrills(withTrills);
    const Levels levels = compareLevels(levelPairs(withTrills, resultOf, review.played));
    summary.hasLevels = levels.isValid;
    if (levels.isValid) summary.dynamics = levels.slope;
    summary.passages = findPassages(results, bars, end);
    return summary;
}
