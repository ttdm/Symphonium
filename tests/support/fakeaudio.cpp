#include "fakeaudio.h"

class FakeDevice : public AudioDevice
{
public:
    explicit FakeDevice(int size) : size(size) { FakeAudio::bufferSize = size; FakeAudio::opened++; }
    ~FakeDevice() override
    {
        const std::lock_guard lock(FakeAudio::mutex);
        FakeAudio::source = nullptr;
    }
    bool start(AudioSource &source) override { FakeAudio::source = &source; return true; }
    int sampleRate() const override { return FakeAudio::sampleRate; }
    int bufferSize() const override { return size; }
    bool isLost() const override { return FakeAudio::isLost; }

private:
    const int size;
};

std::unique_ptr<AudioDevice> openAudioDevice(int bufferSize)
{
    if (!FakeAudio::isPlugged) return nullptr;
    return std::make_unique<FakeDevice>(bufferSize);
}
