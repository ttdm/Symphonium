#include "synthoutput.h"

#include <fluidsynth.h>

#include <algorithm>
#include <cmath>
#include <utility>

static const int POLYPHONY = 512;  // 256 is reached by real songs with the biggest banks
static const float GAIN = 1.6f;    // the songs are played at half the volume by default, see MidiEngine
static const int REVERB_SEND = 90; // of the channels that the song does not set
static const int PERCUSSION = 9; // channel
static const int KEYBOARD = 16, CHANNELS = 32; // first channel of the keyboard, and number of them
static const int ALL_NOTES_OFF = 123, PEDAL = 64, REVERB = 91, VOLUME = 7, PAN = 10, EXPRESSION = 11, RESET_CONTROLLERS = 121;
static const Time MAX_DELAY = 300'000'000; // a note older than that is not played
static const Time RENDER_TIMEOUT = 1'500'000'000;

// ---- FluidSynth ----

class SynthOutput::Synth
{
public:
    Synth(int rate)
    {
        for (int level : {FLUID_PANIC, FLUID_ERR, FLUID_WARN, FLUID_INFO, FLUID_DBG}) fluid_set_log_function(level, nullptr, nullptr);
        settings = new_fluid_settings();
        fluid_settings_setnum(settings, "synth.sample-rate", rate);
        fluid_settings_setnum(settings, "synth.gain", GAIN);
        fluid_settings_setint(settings, "synth.polyphony", POLYPHONY);
        fluid_settings_setint(settings, "synth.midi-channels", CHANNELS);
        fluid_settings_setint(settings, "synth.chorus.active", 0);
        fluid_settings_setint(settings, "synth.reverb.active", 0);
        fluid_settings_setint(settings, "synth.threadsafe-api", 0); // otherwise it locks: only one thread at a time uses it here
        fluid_settings_setint(settings, "synth.lock-memory", 0);
        synth = new_fluid_synth(settings);
        if (synth) fluid_synth_set_channel_type(synth, KEYBOARD + PERCUSSION, CHANNEL_TYPE_DRUM);
    }
    ~Synth()
    {
        delete_fluid_synth(synth);
        delete_fluid_settings(settings);
    }
    bool load(const std::string &path)
    {
        if (!synth || path.empty()) return false;
        const int id = fluid_synth_sfload(synth, path.c_str(), 1);
        if (id == FLUID_FAILED) return false;
        fluid_sfont_t *bank = fluid_synth_get_sfont_by_id(synth, id);
        fluid_synth_bank_select(synth, KEYBOARD + PERCUSSION, 128);
        fluid_synth_program_change(synth, KEYBOARD + PERCUSSION, 0); // it was not for percussion when it was created
        brightPiano = fluid_sfont_get_preset(bank, 0, 0) && !fluid_sfont_get_preset(bank, 0, 1) ? 0 : 1;
        return true;
    }

    // The bright acoustic piano is often chosen instead of the first one: a bank with a single piano plays both
    void setProgram(int channel, int program) noexcept
    {
        fluid_synth_program_change(synth, channel, program == 1 && channel % KEYBOARD != PERCUSSION ? brightPiano : program);
    }

    void setReverb(int percent) noexcept
    {
        if (percent == reverb) return;
        reverb = percent;
        fluid_synth_set_reverb_group_level(synth, -1, percent / 100.);
        fluid_synth_reverb_on(synth, -1, percent > 0);
    }

    fluid_synth_t *synth = nullptr;

private:
    fluid_settings_t *settings = nullptr;
    int reverb = 0, brightPiano = 1; // the last one: program to use instead of 1
};

bool SynthOutput::canPlay(const std::string &bank)
{
    Synth synth(48000);
    if (!synth.load(bank)) return false;
    fluid_synth_noteon(synth.synth, 0, 60, 100);
    std::array<float, 9600> samples;
    fluid_synth_write_float(synth.synth, int(samples.size() / 2), samples.data(), 0, 2, samples.data(), 1, 2);
    return std::any_of(samples.begin(), samples.end(), [](float sample) { return std::abs(sample) > 1e-3f; });
}

// ---- Messages ----

// The program, and its bank
static bool isInstrument(const MidiMessage &message)
{
    const int status = message.data[0] & 0xf0;
    return status == 0xc0 || (status == 0xb0 && (message.data[1] == 0 || message.data[1] == 32));
}

SynthOutput::SynthOutput()
{
    forgetChannels();
    thread = std::thread(&SynthOutput::run, this);
}

SynthOutput::~SynthOutput()
{
    {
        const std::lock_guard lock(mutex);
        isStopping = true;
    }
    condition.notify_one();
    thread.join();
}

void SynthOutput::push(const Event &event) noexcept
{
    if (!queue.push(event)) isOverflowing = true;
}

void SynthOutput::send(const MidiMessage &message, Time when) noexcept { push({when, message, Event::Midi}); }
bool SynthOutput::sendKey(const MidiMessage &message, float volume, Time when) noexcept
{
    push({when, message, Event::Key, volume});
    return true;
}
void SynthOutput::silence() noexcept { push({0, {}, Event::Silence}); }
bool SynthOutput::click(bool first, float volume, Time when) noexcept
{
    push({when, {}, first ? Event::FirstClick : Event::Click, volume});
    return true;
}

// ---- Sound ----

// The messages come with the time at which they were due, and are played exactly one buffer later. So the delay is always
// the same, instead of depending on when the message arrives between two calls.
void SynthOutput::render(float *samples, int frames, Time now) noexcept
{
    if (frames <= 0) return;
    if (newSynth.load() && !oldSynth.load())
    {
        if (Synth *replacement = newSynth.exchange(nullptr))
        {
            oldSynth = synth;
            synth = replacement;
            restoreChannels();
        }
    }
    if (synth) synth->setReverb(wantedReverb);

    const double duration = frames * 1e9 / rate;
    if (std::abs(now - clock) > 2 * duration + 20e6) clock = double(now); // the first one, or after an interruption
    else clock += (now - clock) / 16;
    const double begin = clock - duration; // messages of this time are played by the first frame

    int position = 0;
    while (const Event *next = queue.front())
    {
        const double frame = (next->when - begin) * rate / 1e9;
        if (frame >= frames && frame < 10. * frames) break; // for the next call. Further: a mistake, do not keep it
        const int start = std::clamp(int(frame), position, frames - 1);
        renderPart(samples + 2 * position, start - position);
        position = start;
        apply(*next, now);
        queue.pop();
    }
    if (isOverflowing.exchange(false)) apply({0, {}, Event::Silence}, now);
    renderPart(samples + 2 * position, frames - position);

    // Only when it is too loud: go down at once, and back slowly
    const float release = 1 - std::exp(-1.f / (0.3f * float(rate)));
    for (int i = 0; i < frames; i++)
    {
        const float peak = std::max(std::abs(samples[2 * i]), std::abs(samples[2 * i + 1]));
        limiter += (1 - limiter) * release;
        if (peak * limiter > 0.98f) limiter = 0.98f / peak;
        samples[2 * i] *= limiter;
        samples[2 * i + 1] *= limiter;
    }

    clock += duration; // expected time of the next call
    lastRender = ::now(); // not the one above, that the tests choose
    totalLatency = Time(2 * duration); // the wait above, and the buffer that is being played
}

void SynthOutput::renderPart(float *samples, int frames) noexcept
{
    if (frames <= 0) return;
    if (synth) fluid_synth_write_float(synth->synth, frames, samples, 0, 2, samples, 1, 2);
    else std::fill(samples, samples + 2 * frames, 0.f);

    for (int i = 0; i < frames && clickLevel > 1e-4f; i++)
    {
        const float sample = clickLevel * float(std::sin(clickPhase));
        clickPhase += clickStep;
        clickLevel *= clickDecay;
        samples[2 * i] += sample;
        samples[2 * i + 1] += sample;
    }
}

void SynthOutput::apply(const Event &event, Time now) noexcept
{
    MidiMessage message = event.message;
    auto &data = message.data;
    const int status = data[0] & 0xf0, channel = (data[0] & 0x0f) + (event.kind == Event::Key ? KEYBOARD : 0);
    switch (event.kind)
    {
    case Event::Click:
    case Event::FirstClick:
        if (now - event.when > MAX_DELAY) return;
        clickPhase = 0;
        clickStep = 2 * 3.14159265358979 * (event.kind == Event::FirstClick ? 1760 : 1175) / rate;
        clickLevel = event.volume * (event.kind == Event::FirstClick ? 0.5f : 0.3f);
        clickDecay = std::exp(-1.f / (0.012f * float(rate)));
        return;
    case Event::Silence:
        for (Channel &state : channels) state.controllers[PEDAL] = -1;
        if (!synth) return;
        for (int i = 0; i < CHANNELS; i++)
        {
            fluid_synth_cc(synth->synth, i, PEDAL, 0);
            fluid_synth_all_notes_off(synth->synth, i);
        }
        return;
    case Event::Key:
        if (status == 0xb0 && data[1] == VOLUME) data[1] = EXPRESSION; // a slider of the keyboard: on top of the volume chosen here
        break;
    case Event::Midi:
        break;
    }

    remember(message, channel);
    const bool isForBoth = event.kind == Event::Midi && isInstrument(message);
    if (isForBoth) remember(message, channel + KEYBOARD); // the keyboard has the instruments of the song
    if (!synth) return;
    fluid_synth_t *fluid = synth->synth;
    if (event.kind == Event::Key && status == 0x90 && data[2] > 0)
        fluid_synth_cc(fluid, channel, VOLUME, std::clamp(int(std::lround(90 * std::sqrt(event.volume))), 0, 127)); // twice as loud for 200%
    if (data[0] == 255)
    {
        // as fluid_synth_system_reset(), which allocates memory
        for (int i = 0; i < CHANNELS; i++)
        {
            fluid_synth_all_sounds_off(fluid, i);
            fluid_synth_cc(fluid, i, RESET_CONTROLLERS, 0);
            fluid_synth_bank_select(fluid, i, i % KEYBOARD == PERCUSSION ? 128 : 0);
            fluid_synth_program_change(fluid, i, 0);
            fluid_synth_cc(fluid, i, VOLUME, 100);
            fluid_synth_cc(fluid, i, PAN, 64);
        }
        restoreChannels();
    }
    else if (status == 0x90 && data[2] > 0) { if (now - event.when < MAX_DELAY) fluid_synth_noteon(fluid, channel, data[1], data[2]); }
    else if (status == 0x80 || status == 0x90) fluid_synth_noteoff(fluid, channel, data[1]);
    else if (status == 0xb0 && data[1] == ALL_NOTES_OFF) fluid_synth_all_notes_off(fluid, channel);
    else if (status == 0xb0)
    {
        fluid_synth_cc(fluid, channel, data[1], data[2]);
        if (isForBoth) fluid_synth_cc(fluid, channel + KEYBOARD, data[1], data[2]);
    }
    else if (status == 0xc0)
    {
        synth->setProgram(channel, data[1]);
        if (isForBoth) synth->setProgram(channel + KEYBOARD, data[1]);
    }
    else if (status == 0xa0) fluid_synth_key_pressure(fluid, channel, data[1], data[2]);
    else if (status == 0xd0) fluid_synth_channel_pressure(fluid, channel, data[1]);
    else if (status == 0xe0) fluid_synth_pitch_bend(fluid, channel, data[1] + 128 * data[2]);
}

void SynthOutput::forgetChannels() noexcept
{
    for (Channel &channel : channels)
    {
        channel.program = channel.bend = -1;
        channel.controllers.fill(-1);
    }
}

void SynthOutput::remember(const MidiMessage &message, int number) noexcept
{
    const auto &data = message.data;
    Channel &channel = channels[std::size_t(number)];
    const int status = data[0] & 0xf0;
    if (data[0] == 255) forgetChannels();
    else if (status == 0xc0) channel.program = data[1];
    else if (status == 0xe0) channel.bend = data[1] + 128 * data[2];
    else if (status == 0xb0 && data[1] < channel.controllers.size()) channel.controllers[data[1]] = std::int8_t(data[2]);
}

void SynthOutput::restoreChannels() noexcept
{
    if (!synth) return;
    for (int i = 0; i < CHANNELS; i++)
    {
        const Channel &channel = channels[i];
        for (int controller = 0; controller < int(channel.controllers.size()); controller++)
        {
            const bool isParameter = controller == 6 || controller == 38 || (controller >= 96 && controller <= 101); // their order matters
            if (channel.controllers[controller] >= 0 && !isParameter) fluid_synth_cc(synth->synth, i, controller, channel.controllers[controller]);
        }
        if (channel.controllers[REVERB] < 0) fluid_synth_cc(synth->synth, i, REVERB, REVERB_SEND); // only heard if there is a reverberation
        if (channel.program >= 0) synth->setProgram(i, channel.program);
        if (channel.bend >= 0) fluid_synth_pitch_bend(synth->synth, i, channel.bend);
    }
}

void SynthOutput::dropMessages() noexcept
{
    while (const Event *event = queue.front())
    {
        const int channel = event->message.data[0] & 0x0f;
        if (event->kind == Event::Midi)
        {
            remember(event->message, channel);
            if (isInstrument(event->message)) remember(event->message, channel + KEYBOARD);
        }
        else if (event->kind == Event::Silence) for (Channel &state : channels) state.controllers[PEDAL] = -1;
        queue.pop();
    }
    isOverflowing = false;
}

// ---- Our thread ----

void SynthOutput::open(const Settings &settings)
{
    {
        const std::lock_guard lock(mutex);
        if (isWanted && wanted == settings) return;
        if (!isWanted) currentState = Opening;
        wanted = settings;
        isWanted = hasChanged = true;
    }
    wantedReverb = std::clamp(settings.reverb, 0, 100);
    condition.notify_one();
}

void SynthOutput::close()
{
    {
        const std::lock_guard lock(mutex);
        if (!isWanted) return;
        isWanted = false;
        hasChanged = true;
    }
    condition.notify_one();
}

std::unique_ptr<SynthOutput::Synth> SynthOutput::readBanks(const Settings &settings, int rate)
{
    auto result = std::make_unique<Synth>(rate);
    const bool hasBank = result->load(settings.bank);
    hasTopBank = result->load(settings.topBank); // the last one is searched first
    if (!hasBank && !hasTopBank) return nullptr;
    return result;
}

void SynthOutput::run()
{
    std::unique_ptr<AudioDevice> device;
    Settings current;
    bool areBanksRead = false, hasBanks = false;
    const auto forgetSynths = [&]() { // only without device
        delete std::exchange(synth, nullptr);
        delete newSynth.exchange(nullptr);
        delete oldSynth.exchange(nullptr);
        areBanksRead = hasBanks = false;
    };

    while (true)
    {
        Settings settings;
        bool isOn;
        {
            std::unique_lock lock(mutex);
            const auto isNeeded = [this]() { return hasChanged || isStopping; };
            if (!isWanted) condition.wait(lock, isNeeded);
            else condition.wait_for(lock, std::chrono::milliseconds(currentState == NoDevice ? 2000 : 300), isNeeded); // is the device still there?
            hasChanged = false;
            if (isStopping) break;
            settings = wanted;
            isOn = isWanted;
        }
        delete oldSynth.exchange(nullptr);

        if (!isOn)
        {
            device.reset();
            dropMessages();
            forgetSynths();
            forgetChannels();
            totalLatency = -1;
            currentState = Off;
            continue;
        }

        if (device && (device->isLost() || now() - lastRender > RENDER_TIMEOUT || settings.bufferSize != current.bufferSize)) device.reset();
        const bool isNew = !device;
        if (isNew)
        {
            device = openAudioDevice(settings.bufferSize);
            if (!device)
            {
                dropMessages();
                totalLatency = -1;
                currentState = NoDevice;
                continue;
            }
            if (device->sampleRate() != rate) forgetSynths();
            rate = device->sampleRate();
        }
        if (!areBanksRead || settings.bank != current.bank || settings.topBank != current.topBank)
        {
            areBanksRead = true;
            if (std::unique_ptr<Synth> banks = readBanks(settings, rate)) // otherwise, keep the previous sound
            {
                hasBanks = true;
                delete newSynth.exchange(banks.release());
            }
        }
        current = settings;
        if (isNew)
        {
            if (synth) // from the previous device, that stopped in the middle of the notes
            {
                apply({0, {}, Event::Silence}, 0);
                restoreChannels();
            }
            lastRender = now();
            if (!device->start(*this)) { device.reset(); currentState = NoDevice; continue; }
        }
        currentState = hasBanks ? Playing : NoBank;
    }
    device.reset();
    forgetSynths();
}
