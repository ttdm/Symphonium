// Keeps what the player does, and cuts it into takes for the Review mode. No Qt, and no clock: the events give their time.

#ifndef RECORDER_H
#define RECORDER_H

#include "midiengine.h"
#include "review.h"

#include <map>
#include <optional>
#include <utility>
#include <vector>

enum class TakeEnd
{
    SongEnd,  // the song was played until its end
    LoopEnd,  // the same with a loop
    Stopped   // before the end: stop, jump, other track...
};

struct RecordedTake
{
    Take take;
    TakeEnd reason = TakeEnd::Stopped;
};

// A take is played in one go: it ends when the song restarts or jumps. A pause does not end it, what is played during the pause is ignored.
class Recorder
{
public:
    // "jump" is the number that the events will have, "time" is where the song is
    void start(SharedNotes notes, double duration, const PlaybackSettings &settings, int jump, double time);
    void stop(double time); // can be called at any moment
    bool isOn() const { return isRecording; }

    void add(const NoteEvent &event);
    void follow(const SongPosition &position, double time); // after the events received before this position

    std::vector<RecordedTake> takeFinished(); // since the last call. Those without any note, or too short, are forgotten

private:
    bool isRecording = false;
    bool isOpen = false; // false after the last note, until the song restarts
    SharedNotes notes;
    PlaybackSettings settings;
    double duration = 0;
    int jump = 0, restarts = -1; // -1: not known yet
    Take take;
    std::optional<RecordedTake> previous; // waits for the notes that are played late, after the song restarted
    std::vector<RecordedTake> finished;

    std::map<std::pair<int, int>, std::size_t> heldKeys; // pitch and channel, index in take.played
    std::map<int, std::pair<int, Time>> lastPresses;     // for each pitch, channel and time

    double lastTime() const; // of the notes, before the song restarts
    void open(double begin);
    RecordedTake close(double time);
    void keep(RecordedTake recorded);
    void restart(int number);
    void press(const PlayedNote &note, int channel);
};

#endif // RECORDER_H
