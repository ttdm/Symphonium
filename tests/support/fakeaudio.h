// An audio device that nobody hears, and that only asks for sound when the test tells it
#ifndef FAKEAUDIO_H
#define FAKEAUDIO_H

#include "audiodevice.h"

#include <atomic>
#include <mutex>
#include <vector>

struct FakeAudio
{
    static inline std::atomic<bool> isPlugged{true};  // otherwise, there is no device
    static inline std::atomic<bool> isLost{false};    // the system tells that the device is gone
    static inline std::atomic<AudioSource *> source{nullptr}; // null if there is no open device
    static inline std::mutex mutex; // a real device also waits for the end of render() before it stops
    static inline std::atomic<int> sampleRate{48000}, bufferSize{0}, opened{0};

    static std::vector<float> render(int frames, Time time = now())
    {
        std::vector<float> samples(2 * frames, 99.f);
        const std::lock_guard lock(mutex);
        if (AudioSource *current = source) current->render(samples.data(), frames, time);
        return samples;
    }
};

#endif
