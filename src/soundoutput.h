// Where the MIDI messages go: a MIDI port, or a synthesizer inside the application.
// Everything here is only called by the thread of MidiEngine.

#ifndef SOUNDOUTPUT_H
#define SOUNDOUTPUT_H

#include <chrono>
#include <cstddef>
#include <cstdint>

// In nanoseconds, always of the same clock, that never goes back
using Time = std::int64_t;
inline Time now() { return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct MidiMessage
{
    std::uint8_t data[3] = {};
    std::uint8_t size = 0;
};

class SoundOutput
{
public:
    virtual ~SoundOutput() = default;

    // "when" is the time at which the message was due, possibly just before now. A synthesizer can use it to
    // start the note on the right sample. Must not wait.
    virtual void send(const MidiMessage &message, Time when) noexcept = 0;
    virtual bool sendKey(const MidiMessage &, float /*volume*/, Time /*when*/) noexcept { return false; } // from the keyboard of the player, 1 is the usual volume. False: use send() instead
    virtual void sendSysEx(const std::uint8_t *, std::size_t) noexcept {} // longer messages
    virtual void silence() noexcept = 0; // stop everything, even what was not sent by the application
    virtual bool click(bool /*first*/, float /*volume*/, Time /*when*/) noexcept { return false; } // of a metronome, 1 is the usual volume. False: send a note instead
    virtual bool alive() const noexcept { return true; } // false if the device was lost
    virtual Time latency() const noexcept = 0; // from send() to the sound, -1 if it is unknown
};

#endif // SOUNDOUTPUT_H
