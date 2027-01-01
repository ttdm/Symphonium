// The thread that talks to the MIDI output: nothing else sends messages to it, so the drawing never delays a note.
// The functions can be called by any thread, unless told otherwise. They give a command to the engine, and do not wait.
//
// Without start() there is no thread: the commands are applied at once, and the time is the one given to step().
// The tests use it to go forward without waiting.

#ifndef MIDIENGINE_H
#define MIDIENGINE_H

#include "soundoutput.h"

#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <utility>
#include <vector>

enum class Source { Keyboard, Audio }; // Audio: found in a sound, so never sent back to the output

// Something that the player did
struct NoteEvent
{
    MidiMessage message;
    Source source = Source::Keyboard;
    Time time = 0;       // when it was received
    bool isEcho = false; // sent back by the device, not played
};

class MidiEngine
{
public:
    using Bytes = std::vector<std::uint8_t>;

    MidiEngine();
    ~MidiEngine();
    void start(); // these two by the thread that created the engine
    void stop();  // stops the notes, then the thread

    void receive(const std::uint8_t *data, std::size_t size, Source source = Source::Keyboard); // from an input
    std::vector<NoteEvent> takeEvents(); // what was received since the last call, for the display
    void setRecording(bool on);             // the same events, kept separately for the Review mode
    std::vector<NoteEvent> takeRecording(); // and read only there

    void post(std::function<void()> command); // run by the engine, after the previous commands
    void sync(std::function<void()> command); // the same, but waits for the end. Not from the engine itself

    void setOutput(SoundOutput *output); // waits until the previous one is not used anymore. Can be null
    void setForwarding(bool on);         // send what is received to the output
    void send(const Bytes &message);
    void releaseForwarded();             // stop the notes of the keyboard, before changing a device
    void silenceOutput();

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
    std::vector<std::function<void()>> commands;
    std::vector<NoteEvent> received, events, recording;
    bool isRecording = false;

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
    void forward(const NoteEvent &event);
};

#endif // MIDIENGINE_H
