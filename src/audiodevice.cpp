#include "audiodevice.h"
#include "miniaudio/miniaudio_device.h"

#include <atomic>
#include <chrono>
#include <future>
#include <thread>
#include <vector>

// WASAPI on Windows, Core Audio on macOS, PulseAudio (also given by PipeWire) or ALSA on Linux
class MiniaudioDevice : public AudioDevice
{
public:
    ~MiniaudioDevice() override
    {
        // Closing never ends when the sound server was killed: after one second, leave it alone with its thread
        system->source = nullptr;
        while (system->isRendering) std::this_thread::yield();
        auto closed = std::make_shared<std::promise<void>>();
        std::thread([system = system, closed]() {
            system->close();
            closed->set_value();
        }).detach();
        closed->get_future().wait_for(std::chrono::seconds(1));
    }

    bool open(const std::vector<ma_backend> &backends, int bufferSize)
    {
        // given explicitly: the last one of the default list plays nothing
        ma_context_config contextConfig = ma_context_config_init();
        contextConfig.pulse.pApplicationName = "Symphonium";
        contextConfig.jack.pClientName = "Symphonium";
        system->hasContext = ma_context_init(backends.data(), ma_uint32(backends.size()), &contextConfig, &system->context) == MA_SUCCESS;
        if (!system->hasContext) return false;

        ma_device_config config = ma_device_config_init(ma_device_type_playback);
        config.playback.format = ma_format_f32;
        config.playback.channels = 2;
        config.sampleRate = 0; // the one of the device: converting it would add latency
        config.periodSizeInFrames = ma_uint32(bufferSize);
        config.periods = 2;
        config.performanceProfile = ma_performance_profile_low_latency;
        config.noClip = MA_TRUE;
        config.noFixedSizedCallback = MA_TRUE;
        config.pulse.pStreamNamePlayback = "Symphonium";
        config.pUserData = system.get();
        config.dataCallback = [](ma_device *device, void *samples, const void *, ma_uint32 frames) {
            System *system = static_cast<System *>(device->pUserData); // the samples are already at 0
            system->isRendering = true;
            if (AudioSource *source = system->source) source->render(static_cast<float *>(samples), int(frames), now());
            system->isRendering = false;
        };
        config.notificationCallback = [](const ma_device_notification *notification) {
            if (notification->type == ma_device_notification_type_stopped) static_cast<System *>(notification->pDevice->pUserData)->isStopped = true;
        };
        system->hasDevice = ma_device_init(&system->context, &config, &system->device) == MA_SUCCESS;
        return system->hasDevice;
    }

    bool start(AudioSource &source) override
    {
        system->source = &source;
        system->isStopped = false;
        return ma_device_start(&system->device) == MA_SUCCESS;
    }
    int sampleRate() const override { return int(system->device.sampleRate); }
    int bufferSize() const override { return int(system->device.playback.internalPeriodSizeInFrames); }
    bool isLost() const override { return system->isStopped; }
    ma_backend backend() const { return system->context.backend; }

private:
    struct System
    {
        ma_context context;
        ma_device device;
        bool hasContext = false, hasDevice = false;
        std::atomic<bool> isStopped{false}, isRendering{false};
        std::atomic<AudioSource *> source{nullptr};

        void close()
        {
            if (hasDevice) ma_device_uninit(&device);
            if (hasContext) ma_context_uninit(&context);
        }
    };
    const std::shared_ptr<System> system = std::make_shared<System>();
};

std::unique_ptr<AudioDevice> openAudioDevice(int bufferSize)
{
#if defined(_WIN32)
    const std::vector<ma_backend> backends = {ma_backend_wasapi, ma_backend_dsound, ma_backend_winmm};
#elif defined(__APPLE__)
    const std::vector<ma_backend> backends = {ma_backend_coreaudio};
#else
    // Once a sound server was found, always wait for it: when it restarts, ALSA would take its sound card
    static std::atomic<bool> hasServer{false};
#ifdef HAVE_PIPEWIRE
    if (auto device = openPipeWire(bufferSize))
    {
        hasServer = true;
        return device;
    }
#endif
    std::vector<ma_backend> backends = {ma_backend_pulseaudio};
    if (!hasServer) backends.insert(backends.end(), {ma_backend_alsa, ma_backend_jack});
#endif
    auto device = std::make_unique<MiniaudioDevice>();
    if (!device->open(backends, bufferSize)) return nullptr;
#if !defined(_WIN32) && !defined(__APPLE__)
    if (device->backend() == ma_backend_pulseaudio) hasServer = true;
#endif
    return device;
}
