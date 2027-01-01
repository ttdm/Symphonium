// The sound of Symphonium itself: a synthesizer (FluidSynth) that plays a sound bank on the audio output of the system.
//
// Three threads meet here:
// - MidiEngine gives the messages (the functions of SoundOutput): they only go in a queue,
// - the system asks for the sound (render): it reads the queue, and is the only one to use the synthesizer,
// - ours does everything that takes time: reading the banks, opening the device, finding out that it was lost.

#ifndef SYNTHOUTPUT_H
#define SYNTHOUTPUT_H

#include "audiodevice.h"
#include "soundoutput.h"

#include <array>
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// Between exactly one thread that writes and one that reads. Never waits, never allocates.
template <class T, std::size_t SIZE> class SpscQueue
{
public:
    bool push(const T &value) noexcept // false if it is full
    {
        const std::size_t end = written.load(std::memory_order_relaxed);
        if (end - read.load(std::memory_order_acquire) == SIZE) return false;
        values[end % SIZE] = value;
        written.store(end + 1, std::memory_order_release);
        return true;
    }
    const T *front() const noexcept // null if it is empty
    {
        const std::size_t begin = read.load(std::memory_order_relaxed);
        return begin == written.load(std::memory_order_acquire) ? nullptr : &values[begin % SIZE];
    }
    void pop() noexcept { read.store(read.load(std::memory_order_relaxed) + 1, std::memory_order_release); }

private:
    std::array<T, SIZE> values;
    alignas(64) std::atomic<std::size_t> written{0};
    alignas(64) std::atomic<std::size_t> read{0};
};

class SynthOutput : public SoundOutput, private AudioSource
{
public:
    struct Settings
    {
        std::string bank;     // path in UTF-8 of the bank of every instrument
        std::string topBank;  // used first for the instruments that it has. Empty if there is none
        int bufferSize = 128; // in frames
        int reverb = 0;       // in %
        bool operator==(const Settings &) const = default;
    };
    enum State { Off, Opening, Playing, NoBank, NoDevice };

    SynthOutput();
    ~SynthOutput() override;

    static bool canPlay(const std::string &bank); // without any audio device

    // By any thread, without waiting
    void open(const Settings &settings); // or change the settings
    void close();
    State state() const { return currentState; } // NoDevice: it will be opened again as soon as it is back
    bool isTopBankRead() const { return hasTopBank; }

    // By the thread of MidiEngine
    void send(const MidiMessage &message, Time when) noexcept override;
    bool sendKey(const MidiMessage &message, float volume, Time when) noexcept override;
    void silence() noexcept override;
    bool click(bool first, float volume, Time when) noexcept override;
    bool alive() const noexcept override { return currentState != NoDevice; }
    Time latency() const noexcept override { return totalLatency; }
    // sendSysEx() does nothing: they are resets, that MidiEngine already does, and settings of other devices

private:
    // ---- The messages ----
    struct Event
    {
        enum Kind : std::uint8_t { Midi, Key, Silence, Click, FirstClick };
        Time when = 0;
        MidiMessage message;
        Kind kind = Midi;
        float volume = 1; // of the keys and the clicks
    };
    SpscQueue<Event, 8192> queue;
    std::atomic<bool> isOverflowing{false}; // some messages were lost: stop everything, not to leave a note on
    void push(const Event &event) noexcept;

    // ---- The sound: by the audio device, or by our thread when there is none ----
    class Synth;
    void render(float *samples, int frames, Time now) noexcept override;
    void renderPart(float *samples, int frames) noexcept;
    void apply(const Event &event, Time now) noexcept;
    void remember(const MidiMessage &message, int channel) noexcept;
    void restoreChannels() noexcept;
    void dropMessages() noexcept; // but remember the instruments
    void forgetChannels() noexcept;

    Synth *synth = nullptr;
    std::atomic<Synth *> newSynth{nullptr}, oldSynth{nullptr}; // from our thread and back to it, which deletes it
    struct Channel // to give them to another synthesizer. -1 if it was not received
    {
        int program, bend;
        std::array<std::int8_t, 120> controllers;
    };
    std::array<Channel, 32> channels; // the 16 of the song, then the 16 of the keyboard: it has its own volume, and does not stop the notes of the song
    std::atomic<int> wantedReverb{0};
    int rate = 48000;
    double clock = 0;      // time of the current call, without its irregularities
    float limiter = 1;     // what prevents the sound from being too loud
    double clickPhase = 0, clickStep = 0;
    float clickLevel = 0, clickDecay = 0;
    std::atomic<Time> lastRender{0}, totalLatency{-1};

    // ---- Our thread ----
    void run();
    std::unique_ptr<Synth> readBanks(const Settings &settings, int rate);
    std::mutex mutex; // never used by the two others
    std::condition_variable condition;
    Settings wanted;
    bool isWanted = false, hasChanged = false, isStopping = false;
    std::atomic<State> currentState{Off};
    std::atomic<bool> hasTopBank{false};
    std::thread thread; // the last one: it uses everything else
};

#endif // SYNTHOUTPUT_H
