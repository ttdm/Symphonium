// PipeWire, the sound server of most Linux systems. Talking to it directly instead of through its imitation of
// PulseAudio saves 10 to 20 ms. The library is opened at run time: the same executable also works without it.

#include "audiodevice.h"

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>

#include <dlfcn.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>

namespace {

struct Library
{
#define PIPEWIRE_FUNCTIONS(f) f(pw_init) f(pw_get_library_version) f(pw_properties_new) \
    f(pw_thread_loop_new) f(pw_thread_loop_destroy) f(pw_thread_loop_start) f(pw_thread_loop_stop) f(pw_thread_loop_get_loop) \
    f(pw_stream_new_simple) f(pw_stream_connect) f(pw_stream_destroy) f(pw_stream_dequeue_buffer) f(pw_stream_queue_buffer)
#define DECLARE(name) decltype(&::name) name = nullptr;
    PIPEWIRE_FUNCTIONS(DECLARE)
    bool isLoaded = false;

    Library()
    {
        void *library = dlopen("libpipewire-0.3.so.0", RTLD_NOW | RTLD_LOCAL); // never closed: it has its own threads
        if (!library) return;
        bool isComplete = true;
#define FIND(name) name = reinterpret_cast<decltype(name)>(dlsym(library, #name)); isComplete = isComplete && name;
        PIPEWIRE_FUNCTIONS(FIND)
        // Before 0.3.49 the size asked by the server is not given, and distributions still used PulseAudio for the sound
        int major = 0, minor = 0, micro = 0;
        if (!isComplete || std::sscanf(pw_get_library_version(), "%d.%d.%d", &major, &minor, &micro) != 3) return;
        if (major == 0 && (minor < 3 || (minor == 3 && micro < 49))) return;
        pw_init(nullptr, nullptr);
        isLoaded = true;
    }
};

// The beginning of pw_buffer since 0.3.49, for the headers of an older version
struct Buffer
{
    spa_buffer *buffer;
    void *userData;
    std::uint64_t size;
    std::uint64_t requested;
};

const int RATE = 48000, CHANNELS = 2;

class PipeWireDevice : public AudioDevice
{
public:
    explicit PipeWireDevice(const Library &library) : pw(library) {}
    ~PipeWireDevice() override
    {
        if (loop) pw.pw_thread_loop_stop(loop);
        if (stream) pw.pw_stream_destroy(stream);
        if (loop) pw.pw_thread_loop_destroy(loop);
    }

    bool open(int bufferSize)
    {
        loop = pw.pw_thread_loop_new("symphonium-sound", nullptr);
        if (!loop) return false;
        char latency[32];
        std::snprintf(latency, sizeof latency, "%d/%d", bufferSize, RATE);
        pw_properties *properties = pw.pw_properties_new(PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Playback", PW_KEY_MEDIA_ROLE, "Music",
                                                         PW_KEY_APP_NAME, "Symphonium", PW_KEY_NODE_NAME, "Symphonium", PW_KEY_NODE_LATENCY, latency, nullptr);
        events.version = PW_VERSION_STREAM_EVENTS;
        events.state_changed = [](void *device, pw_stream_state, pw_stream_state state, const char *) {
            static_cast<PipeWireDevice *>(device)->state = state;
        };
        events.process = [](void *device) { static_cast<PipeWireDevice *>(device)->process(); };
        stream = pw.pw_stream_new_simple(pw.pw_thread_loop_get_loop(loop), "Symphonium", properties, &events, this);
        if (!stream) return false; // no server

        std::uint8_t memory[1024];
        spa_pod_builder builder = {};
        builder.data = memory;
        builder.size = sizeof memory;
        spa_audio_info_raw format = {};
        format.format = SPA_AUDIO_FORMAT_F32;
        format.rate = RATE;
        format.channels = CHANNELS;
        format.position[0] = SPA_AUDIO_CHANNEL_FL;
        format.position[1] = SPA_AUDIO_CHANNEL_FR;
        const spa_pod *parameters[] = {spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &format)};
        if (pw.pw_stream_connect(stream, PW_DIRECTION_OUTPUT, PW_ID_ANY, pw_stream_flags(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS | PW_STREAM_FLAG_RT_PROCESS),
                                 parameters, 1) < 0) return false;
        if (pw.pw_thread_loop_start(loop) < 0) return false;

        // PipeWire may only be there for the video: then nothing ever asks for sound
        for (int i = 0; i < 100 && frames == 0 && state != PW_STREAM_STATE_ERROR; i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        return frames > 0;
    }

    bool start(AudioSource &newSource) override
    {
        source = &newSource;
        return !isLost();
    }
    int sampleRate() const override { return RATE; }
    int bufferSize() const override { return frames; }
    bool isLost() const override { return state == PW_STREAM_STATE_ERROR || state == PW_STREAM_STATE_UNCONNECTED; }

private:
    void process() noexcept
    {
        pw_buffer *buffer = pw.pw_stream_dequeue_buffer(stream);
        if (!buffer) return;
        spa_data &data = buffer->buffer->datas[0];
        const std::uint32_t stride = CHANNELS * sizeof(float);
        std::uint32_t count = data.maxsize / stride;
        if (const std::uint64_t requested = reinterpret_cast<const Buffer *>(buffer)->requested) count = std::uint32_t(std::min<std::uint64_t>(count, requested));
        if (!data.data) count = 0;
        float *samples = static_cast<float *>(data.data);
        if (AudioSource *current = source) current->render(samples, int(count), now());
        else std::fill(samples, samples + count * CHANNELS, 0.f);
        data.chunk->offset = 0;
        data.chunk->stride = stride;
        data.chunk->size = count * stride;
        frames = int(count);
        pw.pw_stream_queue_buffer(stream, buffer);
    }

    const Library &pw;
    pw_thread_loop *loop = nullptr;
    pw_stream *stream = nullptr;
    pw_stream_events events = {};
    std::atomic<int> state{PW_STREAM_STATE_CONNECTING}, frames{0};
    std::atomic<AudioSource *> source{nullptr};
};

} // namespace

std::unique_ptr<AudioDevice> openPipeWire(int bufferSize)
{
    static const Library library;
    if (!library.isLoaded) return nullptr;
    auto device = std::make_unique<PipeWireDevice>(library);
    if (!device->open(bufferSize)) return nullptr;
    return device;
}
