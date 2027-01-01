// The thread that plays the song and talks to the MIDI output: nothing else sends messages to it, so the drawing
// never delays a note.
// The functions can be called by any thread, unless told otherwise. They give a command to the engine, and do not wait.
//
// Without start() there is no thread: the commands are applied at once, and the time is the one given to step().
// The tests use it to go forward without waiting.

#ifndef MIDIENGINE_H
#define MIDIENGINE_H

#include "soundoutput.h"

#include <array>
#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <utility>
#include <variant>
#include <vector>

enum class Source { Keyboard, Audio }; // Audio: found in a sound, so never sent back to the output

// Something that the player did
struct NoteEvent
{
    MidiMessage message;
    Source source = Source::Keyboard;
    Time time = 0;       // when it was received
    bool isEcho = false; // sent back by the device, not played
    double songTime = 0; // at this moment, in seconds
    double speed = 0;    // of the song, 0 if it was not moving
    int jump = 0, restarts = 0; // like in SongPosition: between two jumps or restarts, songTime never goes back
};

// What the engine needs from a MIDI file. Never modified once it is given to the engine.
struct PlayableSong
{
    struct Event
    {
        double seconds;
        int track;
        std::vector<std::uint8_t> message;
    };
    struct Beat { double seconds; bool isFirst; }; // of its measure
    std::vector<Event> events; // sorted by time, without the meta events
    std::vector<Beat> beats;   // sorted by time, empty if they are unknown
    double duration = 0;       // in seconds
};

// What the user chose. Given as a whole, so that the engine never uses only a part of a change.
struct PlaybackSettings
{
    enum Mode { Listen, Learn, Play }; // in Learn mode, the song only goes forward with advanceTo()
    bool isPlaying = false;
    int mode = Listen;
    int track = 0; // from 1, 0 for all of them
    double speed = 1;
    int transpose = 0;
    bool isLoopOn = false;
    double loopBegin = 0, loopEnd = 0;
    double pause = 0; // between two repeats, half before the song and half after
    bool separateChannels = false;
    double volume = 1;
    bool hasDevice = false; // otherwise, the volumes are not sent
    bool isMetronomeOn = false;
    double metronomeVolume = 1; // does not depend on the one of the song

    bool operator==(const PlaybackSettings &) const = default;
    bool isInLoop(double time) const { return !isLoopOn || (time >= loopBegin && time <= loopEnd); }
    double end(double duration) const; // time at which the song restarts
    double restarted(double duration, double time) const; // the same time if it does not have to change
};

// Where the song is. It moves by itself between two steps of the engine.
struct SongPosition
{
    double time = 0; // in seconds
    Time since = 0;
    double speed = 0;
    int jump = 0;     // number of the last one that was applied
    int restarts = 0; // how many times the end was reached

    double at(Time now) const { return now > since ? time + (now - since) / 1e9 * speed : time; }
};

class MidiEngine
{
public:
    MidiEngine();
    ~MidiEngine();
    void start(); // these two by the thread that created the engine
    void stop();  // stops the notes, then the thread
    bool hasThread() const { return isRunning; }

    void receive(const std::uint8_t *data, std::size_t size, Source source = Source::Keyboard); // from an input
    std::vector<NoteEvent> takeEvents(); // what was received since the last call, for the display
    void setRecording(bool on);             // the same events, kept separately for the Review mode
    std::vector<NoteEvent> takeRecording(); // and read only there

    void post(std::function<void()> command); // run by the engine, after the previous commands
    void sync(std::function<void()> command); // the same, but waits for the end. Not from the engine itself

    void setOutput(SoundOutput *output); // waits until the previous one is not used anymore. Can be null
    void setForwarding(bool on, double volume = 1); // send what is received to the output
    void releaseForwarded();             // stop the notes of the keyboard, before changing a device
    void silenceOutput();
    void forgetDevice();                 // the output is a new device: send it the volumes and the instruments

    // "jump" comes back in position(), to know if it is already the one after the jump
    void setSong(std::shared_ptr<const PlayableSong> song, double time, int jump);
    void setPlayback(const PlaybackSettings &settings);
    void jumpTo(double time, int jump);
    void advanceTo(double time); // in Learn mode
    void silence();              // stop the notes started by the song
    SongPosition position();

    // Apply the commands. Returns the time at which it has to be called again, even if nothing happens
    Time step(Time now);
    static constexpr Time never = INT64_MAX;

private:
    class Waker; // how the thread sleeps
    std::unique_ptr<Waker> waker;
    std::thread thread;
    std::atomic<bool> isRunning{false};
    void run();
    void wake();

    // Shared by the threads, never locked while something is sent
    std::mutex mutex;
    std::vector<std::variant<std::function<void()>, NoteEvent>> commands; // and what was received, in the order
    std::vector<NoteEvent> events, recording;
    bool isRecording = false;
    SongPosition publishedPosition;

    // ---- From here, only used by the engine ----

    std::atomic<Time> currentTime{0}; // of the last step
    bool isStopping = false;
    SoundOutput *output = nullptr;
    void deliver(const std::uint8_t *data, std::size_t size, Time when);
    void release(std::set<std::pair<int, int>> &notes, std::set<int> &pedals);

    std::deque<std::pair<MidiMessage, Time>> sentMessages; // the last ones
    bool isEcho(const NoteEvent &event);

    bool isForwarding = false;
    std::set<std::pair<int, int>> forwardedNotes; // channel, note
    std::set<int> forwardedPedals;                // channels
    double keyboardVolume = 1;
    void forward(const NoteEvent &event);
    void deliverKey(MidiMessage message, Time when);
    void releaseKeys();
    void read(NoteEvent &event);

    using Bytes = std::vector<std::uint8_t>;
    std::shared_ptr<const PlayableSong> song = std::make_shared<PlayableSong>();
    PlaybackSettings settings;
    SongPosition current;
    std::size_t nextEvent = 0, nextBeat = 0; // of the song
    bool isMoving() const { return settings.isPlaying && settings.mode != PlaybackSettings::Learn; }
    Time timeOf(double seconds) const; // when the song will be there
    void stopClock();                  // before changing something that moves it
    void jump(double time);
    void play(double until);
    bool isPlayedByTheSong(int track) const;
    void click(double until); // the beats before this time
    void sendEvent(const PlayableSong::Event &event, Time when);
    void send(const Bytes &message, Time when);
    void silenceSong();
    std::set<std::pair<int, int>> soundingNotes; // started by the song: channel, note
    std::set<int> pedals;                        // channels

    struct Instrument // of a channel, -1 if it was not chosen
    {
        int bankHigh = -1, bankLow = -1, program = -1;
        bool read(const Bytes &message); // false if the message does not change the instrument
    };
    std::array<Instrument, 16> sentInstruments; // what the device knows
    bool hasJumped = true;                      // since the last event was read
    std::set<int> songChannels;                 // used by the notes that the song plays by itself
    void restoreInstruments();
    void sendInstrument(int channel, const Instrument &instrument);

    std::array<int, 16> volumes, sentVolumes; // of the song, and what the device knows (-1 if nothing)
    Time nextVolume = 0;                      // not before
    int channelVolume(int channel) const;     // multiplied by the one of the user
    int findNewVolume() const;                // channel, -1 if there is none
    void sendVolume(int channel);
};

#endif // MIDIENGINE_H
