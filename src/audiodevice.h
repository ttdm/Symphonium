// A stereo output of the system. It only knows how to ask for sound: see SynthOutput for what is played.

#ifndef AUDIODEVICE_H
#define AUDIODEVICE_H

#include "soundoutput.h"

#include <memory>

class AudioSource
{
public:
    virtual ~AudioSource() = default;
    // Called by the thread of the system that plays the sound: must not wait, allocate memory or lock anything.
    // "samples": left and right alternately, to be filled. "now" is the time of the call.
    virtual void render(float *samples, int frames, Time now) noexcept = 0;
};

class AudioDevice
{
public:
    virtual ~AudioDevice() = default; // stops: the source is not used anymore afterwards
    virtual bool start(AudioSource &source) = 0;
    virtual int sampleRate() const = 0;
    virtual int bufferSize() const = 0;     // what the system accepted, in frames
    virtual bool isLost() const { return false; } // some systems tell nothing: also check that render() is called
};

// The default output of the system. Null if there is none. Can take a second: not for the thread of the interface.
std::unique_ptr<AudioDevice> openAudioDevice(int bufferSize);

#ifdef HAVE_PIPEWIRE
std::unique_ptr<AudioDevice> openPipeWire(int bufferSize); // null if PipeWire does not play the sound of this computer
#endif

#endif // AUDIODEVICE_H
