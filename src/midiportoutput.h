// A MIDI port of the system. Only used by the thread of MidiEngine, even to list the ports.

#ifndef MIDIPORTOUTPUT_H
#define MIDIPORTOUTPUT_H

#include "RTMIDI/RtMidi.h"
#include "soundoutput.h"

#include <memory>

class MidiPortOutput : public SoundOutput
{
public:
    explicit MidiPortOutput(RtMidi::Api api) : port(std::make_unique<RtMidiOut>(api)) {}

    void send(const MidiMessage &message, Time) noexcept override { write(message.data, message.size); }
    void sendSysEx(const std::uint8_t *data, std::size_t size) noexcept override { write(data, size); }
    void silence() noexcept override
    {
        for (int channel = 0; channel < 16; channel++)
        {
            const std::uint8_t allNotesOff[3] = {std::uint8_t(0xb0 + channel), 123, 0};
            write(allNotesOff, 3);
        }
    }
    Time latency() const noexcept override { return -1; }

    const std::unique_ptr<RtMidiOut> port;

private:
    void write(const std::uint8_t *data, std::size_t size) noexcept
    {
        try { port->sendMessage(data, size); }
        catch (...) {} // RtMidi already wrote the error on the console
    }
};

#endif // MIDIPORTOUTPUT_H
