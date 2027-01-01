#include "recorder.h"

#include <algorithm>
#include <cmath>

static const int PERCUSSION = 9;
static const double REACTION = 0.3;     // after a jump, before which nobody can play, in real seconds
static const double LATE = 1;           // how long the last notes are waited for
static const double CLOSE = 0.5;        // between a note and the press that could play it
static const std::size_t MIN_NOTES = 5; // in a take that was stopped
static const Time SAME_KEY = 20'000'000;

static bool isExpected(const Take &take, int pitch, double time, double speed)
{
    return std::any_of(take.notes->begin(), take.notes->end(), [&](const SongNote &note) {
        if (take.track == -1 ? note.isPercussion() : note.track != take.track) return false;
        return note.transposed(take.transpose) == pitch && note.start >= take.begin && note.start <= take.end && std::abs(note.start - time) <= CLOSE * speed;
    });
}

double Recorder::lastTime() const { return settings.isLoopOn ? std::min(settings.loopEnd, duration) : duration; }

void Recorder::start(SharedNotes newNotes, double newDuration, const PlaybackSettings &newSettings, int newJump, double time)
{
    stop(time);
    if (jump != newJump) restarts = -1;
    isRecording = true;
    notes = std::move(newNotes);
    duration = newDuration;
    settings = newSettings;
    jump = newJump;
    const double first = settings.isLoopOn ? settings.loopBegin : 0;
    open(time > first ? time + REACTION * settings.speed : -INFINITY);
}

void Recorder::open(double begin)
{
    isOpen = true;
    heldKeys.clear();
    take = Take();
    take.notes = notes;
    take.transpose = settings.transpose;
    take.track = settings.track - 1;
    take.begin = settings.isLoopOn ? std::max(begin, settings.loopBegin) : begin;
    if (settings.isLoopOn) take.end = settings.loopEnd;
}

RecordedTake Recorder::close(double time)
{
    isOpen = false;
    for (const auto &[key, index] : heldKeys) take.played[index].end = std::max(time, take.played[index].time);
    heldKeys.clear();
    RecordedTake recorded;
    if (time >= lastTime()) recorded.reason = settings.isLoopOn ? TakeEnd::LoopEnd : TakeEnd::SongEnd;
    else
    {
        take.end = time;
        take.isInterrupted = true;
    }
    recorded.take = std::move(take);
    return recorded;
}

void Recorder::keep(RecordedTake recorded)
{
    if (recorded.take.played.size() >= (recorded.take.isInterrupted ? MIN_NOTES : 1)) finished.push_back(std::move(recorded));
}

void Recorder::stop(double time)
{
    if (previous) keep(*std::exchange(previous, std::nullopt));
    if (isOpen) keep(close(time));
    isRecording = false;
}

// The song went back to its beginning, or to the one of the loop
void Recorder::restart(int number)
{
    restarts = number;
    if (previous) keep(*std::exchange(previous, std::nullopt));
    const double end = settings.end(duration), begin = settings.restarted(duration, INFINITY);
    if (isOpen) previous = close(end);
    open(-INFINITY);
    if (!previous) return;

    // Played early: a note of this turn, just before its beginning
    std::vector<PlayedNote> &played = previous->take.played;
    for (auto note = played.begin(); note != played.end();)
    {
        const double time = begin + note->time - end;
        const bool isEarly = note->time >= end - CLOSE * note->speed && isExpected(take, note->pitch, time, note->speed)
                             && !isExpected(previous->take, note->pitch, note->time, note->speed);
        if (!isEarly) { ++note; continue; }
        take.played.push_back(*note);
        take.played.back().time = time;
        take.played.back().end = NAN;
        note = played.erase(note);
    }
}

void Recorder::follow(const SongPosition &position, double time)
{
    if (!isRecording || position.jump != jump) return;
    if (restarts == -1) restarts = position.restarts;
    if (position.restarts > restarts) restart(position.restarts);

    if (position.speed > 0) settings.speed = position.speed;
    const double late = LATE * settings.speed;
    if (isOpen && time >= lastTime() + late && time < settings.end(duration)) keep(close(time)); // the song will restart much later
    if (previous && settings.end(duration) - lastTime() + time - settings.restarted(duration, INFINITY) >= late) keep(*std::exchange(previous, std::nullopt));
}

void Recorder::add(const NoteEvent &event)
{
    if (!isRecording || event.jump != jump) return; // received just before the jump
    if (restarts == -1) restarts = event.restarts;
    if (event.restarts > restarts) restart(event.restarts);
    if (event.isEcho || event.message.size < 3 || !isOpen) return;

    const std::uint8_t *data = event.message.data;
    const int status = data[0] & 0xf0, channel = data[0] & 0x0f, pitch = data[1];
    if (channel == PERCUSSION) return; // the automatic rhythms of some keyboards
    if (status != 0x90 && status != 0x80) return;

    // in both cases, the previous note of this key is over
    const auto held = heldKeys.find({pitch, channel});
    if (held != heldKeys.end())
    {
        PlayedNote &note = take.played[held->second];
        note.end = std::max(event.songTime, note.time);
        heldKeys.erase(held);
    }
    if (status == 0x80 || data[2] == 0 || event.speed <= 0) return;

    // some keyboards send each key on two channels
    const auto last = lastPresses.find(pitch);
    if (last != lastPresses.end() && last->second.first != channel && event.time - last->second.second <= SAME_KEY) return;
    lastPresses[pitch] = {channel, event.time};

    PlayedNote note;
    note.time = event.songTime;
    note.pitch = pitch;
    note.level = data[2];
    note.speed = event.speed;
    press(note, channel);
}

void Recorder::press(const PlayedNote &note, int channel)
{
    if (previous) // maybe the end of the previous turn, played late
    {
        PlayedNote late = note;
        late.time = settings.end(duration) + note.time - settings.restarted(duration, INFINITY);
        if (isExpected(previous->take, late.pitch, late.time, late.speed))
        {
            previous->take.played.push_back(late);
            if (!isExpected(take, note.pitch, note.time, note.speed)) return;
        }
    }
    heldKeys[{note.pitch, channel}] = take.played.size();
    take.played.push_back(note);
}

std::vector<RecordedTake> Recorder::takeFinished() { return std::exchange(finished, {}); }
