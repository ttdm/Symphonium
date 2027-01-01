#include "midiengine.h"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <future>
#ifdef __APPLE__
#include <pthread.h>
#endif

static const int PERCUSSION = 9;      // channel 10 for the musicians: each note is an instrument, without pitch
static const int DEFAULT_VOLUME = 64; // according to the MIDI documentation
static const int FIRST_BEAT = 76, OTHER_BEAT = 77; // wood blocks, in the percussion
static const Time VOLUME_PERIOD = 4'000'000;

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

// The usual ways to wait are only precise to 15.6 ms on Windows
class MidiEngine::Waker
{
public:
    Waker()
    {
        event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
        if (!timer) timer = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS); // before Windows 10 1803
    }
    ~Waker()
    {
        CloseHandle(event);
        CloseHandle(timer);
    }
    void wake() { SetEvent(event); }
    void waitUntil(Time time)
    {
        if (time == never) { WaitForSingleObject(event, INFINITE); return; }
        const Time delay = time - now();
        if (delay <= 0) return;
        LARGE_INTEGER due;
        due.QuadPart = -(delay / 100 + 1); // negative: from now, in units of 100 ns
        SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
        const HANDLE handles[] = {event, timer};
        WaitForMultipleObjects(2, handles, FALSE, INFINITE);
    }

private:
    HANDLE event, timer;
};

#else

class MidiEngine::Waker
{
public:
    void wake()
    {
        {
            const std::lock_guard lock(mutex);
            isAwake = true;
        }
        condition.notify_one();
    }
    void waitUntil(Time time)
    {
        std::unique_lock lock(mutex);
        const auto awake = [this]() { return isAwake; };
        if (time == never) condition.wait(lock, awake);
        else condition.wait_until(lock, std::chrono::steady_clock::time_point(std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::nanoseconds(time))), awake);
        isAwake = false;
    }

private:
    std::mutex mutex;
    std::condition_variable condition;
    bool isAwake = false;
};

#endif

// ---- Thread ----

MidiEngine::MidiEngine() : waker(std::make_unique<Waker>())
{
    volumes.fill(DEFAULT_VOLUME);
    sentVolumes.fill(-1);
}

MidiEngine::~MidiEngine() { stop(); }

void MidiEngine::start()
{
    if (isRunning) return;
    isStopping = false;
    isRunning = true;
    thread = std::thread(&MidiEngine::run, this);
}

void MidiEngine::stop()
{
    post([this]() {
        silenceSong();
        releaseKeys();
        isStopping = true;
    });
    if (!isRunning) return;
    thread.join();
    isRunning = false;
}

void MidiEngine::run()
{
#ifdef _WIN32
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED); // needed by the synthesizer of Windows
#endif
#ifdef __APPLE__
    pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0); // macOS delays the timers of the other threads to save energy
#endif
    while (true)
    {
        const Time next = step(now());
        if (isStopping) break;
        waker->waitUntil(next);
    }
#ifdef _WIN32
    if (SUCCEEDED(com)) CoUninitialize();
#endif
}

void MidiEngine::wake()
{
    if (isRunning) waker->wake();
    else step(currentTime);
}

void MidiEngine::post(std::function<void()> command)
{
    {
        const std::lock_guard lock(mutex);
        commands.push_back(std::move(command));
    }
    wake();
}

void MidiEngine::sync(std::function<void()> command)
{
    const auto task = std::make_shared<std::packaged_task<void()>>(std::move(command)); // may outlive this call
    std::future<void> done = task->get_future();
    post([task]() { (*task)(); });
    done.get();
}

Time MidiEngine::step(Time now)
{
    currentTime = now;
    decltype(commands) newCommands;
    {
        const std::lock_guard lock(mutex);
        newCommands.swap(commands);
    }
    for (auto &command : newCommands)
    {
        if (NoteEvent *event = std::get_if<NoteEvent>(&command)) read(*event);
        else std::get<0>(command)();
    }

    Time next = never;
    if (settings.hasDevice)
    {
        const int channel = findNewVolume();
        if (channel != -1 && now >= nextVolume) sendVolume(channel);
        if (findNewVolume() != -1) next = nextVolume;
    }
    if (isMoving())
    {
        play(current.at(now));
        const double time = current.at(now), restarted = settings.restarted(song->duration, time);
        if (restarted != time)
        {
            if (restarted < time) current.restarts++;
            jump(restarted);
        }
        next = std::min(next, std::max(timeOf(settings.end(song->duration)), now + 1'000'000)); // not too often if the song is empty
        if (nextEvent < song->events.size()) next = std::min(next, timeOf(song->events[nextEvent].seconds));
        if (settings.isMetronomeOn && nextBeat < song->beats.size()) next = std::min(next, timeOf(song->beats[nextBeat].seconds));
    }
    {
        const std::lock_guard lock(mutex);
        publishedPosition = current;
    }
    return std::max(next, now + 1);
}

// ---- Input ----

void MidiEngine::receive(const std::uint8_t *data, std::size_t size, Source source)
{
    NoteEvent event;
    if (size == 0 || size > sizeof event.message.data) return;
    std::memcpy(event.message.data, data, size);
    event.message.size = std::uint8_t(size);
    event.source = source;
    event.time = isRunning ? now() : currentTime.load();
    {
        const std::lock_guard lock(mutex);
        commands.push_back(event);
    }
    wake();
}

void MidiEngine::read(NoteEvent &event)
{
    event.isEcho = event.source == Source::Keyboard && isEcho(event);
    event.songTime = current.at(event.time);
    event.speed = current.speed;
    event.jump = current.jump;
    event.restarts = current.restarts;
    if (isForwarding && event.source == Source::Keyboard && !event.isEcho) forward(event);

    const std::lock_guard lock(mutex);
    events.push_back(event);
    if (isRecording) recording.push_back(event);
}

std::vector<NoteEvent> MidiEngine::takeEvents()
{
    const std::lock_guard lock(mutex);
    return std::exchange(events, {});
}

void MidiEngine::setRecording(bool on)
{
    const std::lock_guard lock(mutex);
    isRecording = on;
    recording.clear();
}

std::vector<NoteEvent> MidiEngine::takeRecording()
{
    const std::lock_guard lock(mutex);
    return std::exchange(recording, {});
}

static bool operator==(const MidiMessage &a, const MidiMessage &b) { return a.size == b.size && !std::memcmp(a.data, b.data, a.size); }

// Some devices, and "Midi Through" on Linux, send back what they receive: these messages do not come from the player.
// A device answers in a few ms, nobody repeats a key that fast.
bool MidiEngine::isEcho(const NoteEvent &event)
{
    const Time maxDelay = 30'000'000;
    while (!sentMessages.empty() && event.time - sentMessages.front().second > maxDelay) sentMessages.pop_front();
    for (auto sent = sentMessages.begin(); sent != sentMessages.end(); ++sent)
    {
        if (sent->second > event.time || !(sent->first == event.message)) continue;
        sentMessages.erase(sent);
        return true;
    }
    return false;
}

void MidiEngine::forward(const NoteEvent &event)
{
    const MidiMessage &message = event.message;
    const int status = message.data[0] & 0xf0, channel = message.data[0] & 0x0f;
    const bool isOn = message.data[2] > 0;
    if (status == 0x90 && isOn) forwardedNotes.insert({channel, message.data[1]});
    if (status == 0x80 || (status == 0x90 && !isOn)) forwardedNotes.erase({channel, message.data[1]});
    if (status == 0xb0 && message.data[1] == 64)
    {
        if (isOn) forwardedPedals.insert(channel);
        else forwardedPedals.erase(channel);
    }
    deliverKey(message, event.time);
}

// A MIDI device has no other volume for the keys: they are pressed harder, or softer
void MidiEngine::deliverKey(MidiMessage message, Time when)
{
    if (!output || output->sendKey(message, float(keyboardVolume), when)) return;
    if ((message.data[0] & 0xf0) == 0x90 && message.data[2] > 0) message.data[2] = std::uint8_t(std::clamp(message.data[2] * keyboardVolume, 1., 127.));
    deliver(message.data, message.size, when);
}

void MidiEngine::releaseKeys()
{
    for (const auto &[channel, note] : std::exchange(forwardedNotes, {})) deliverKey({{std::uint8_t(0x80 + channel), std::uint8_t(note), 0}, 3}, currentTime);
    for (int channel : std::exchange(forwardedPedals, {})) deliverKey({{std::uint8_t(0xb0 + channel), 64, 0}, 3}, currentTime);
}

void MidiEngine::setForwarding(bool on, double volume)
{
    post([this, on, volume]() {
        keyboardVolume = volume;
        if (isForwarding && !on) releaseKeys(); // their "note off" will not be forwarded
        isForwarding = on;
    });
}

// ---- Output ----

void MidiEngine::setOutput(SoundOutput *newOutput)
{
    sync([this, newOutput]() {
        silenceSong();
        releaseKeys();
        output = newOutput;
    });
}

void MidiEngine::releaseForwarded()
{
    post([this]() { releaseKeys(); });
}

void MidiEngine::silenceOutput()
{
    post([this]() { if (output) output->silence(); });
}

void MidiEngine::deliver(const std::uint8_t *data, std::size_t size, Time when)
{
    if (!output || size == 0) return;
    MidiMessage message;
    if (size > sizeof message.data)
    {
        output->sendSysEx(data, size);
        return;
    }
    std::memcpy(message.data, data, size);
    message.size = std::uint8_t(size);
    sentMessages.push_back({message, currentTime});
    if (sentMessages.size() > 1000) sentMessages.pop_front(); // when there is no input to compare them with
    output->send(message, when);
}

void MidiEngine::release(std::set<std::pair<int, int>> &notes, std::set<int> &pedals)
{
    for (const auto &[channel, note] : std::exchange(notes, {}))
    {
        const std::uint8_t noteOff[3] = {std::uint8_t(0x80 + channel), std::uint8_t(note), 0};
        deliver(noteOff, 3, currentTime);
    }
    for (int channel : std::exchange(pedals, {}))
    {
        const std::uint8_t pedalUp[3] = {std::uint8_t(0xb0 + channel), 64, 0};
        deliver(pedalUp, 3, currentTime);
    }
}

// ---- Song ----

double PlaybackSettings::end(double duration) const
{
    return (isLoopOn ? std::min(loopEnd, duration) : duration) + pause / 2;
}

double PlaybackSettings::restarted(double duration, double time) const
{
    if (time > end(duration)) time = -pause / 2;
    if (isLoopOn) time = std::max(time, loopBegin - pause / 2);
    return time;
}

void MidiEngine::setSong(std::shared_ptr<const PlayableSong> newSong, double time, int number)
{
    post([this, newSong, time, number]() {
        song = newSong;
        jump(time);
        current.jump = number;
        volumes.fill(DEFAULT_VOLUME);
        if (!settings.hasDevice) return;

        send({255}, currentTime); // reset
        // many devices ignore the reset: put back the default instruments changed by the previous song
        for (int channel = 0; channel < 16; channel++) sendInstrument(channel, Instrument());
        for (int channel = 0; channel < 16; channel++) sendVolume(channel);
    });
}

void MidiEngine::setPlayback(const PlaybackSettings &newSettings)
{
    post([this, newSettings]() {
        stopClock();
        // the "note off" would be different, or would not be read
        if ((settings.isPlaying && !newSettings.isPlaying) || settings.mode != newSettings.mode || settings.track != newSettings.track
            || settings.transpose != newSettings.transpose || settings.separateChannels != newSettings.separateChannels) silenceSong();
        settings = newSettings;
        current.speed = isMoving() ? settings.speed : 0;
    });
}

void MidiEngine::jumpTo(double time, int number)
{
    post([this, time, number]() {
        jump(time);
        current.jump = number;
    });
}

void MidiEngine::advanceTo(double time)
{
    post([this, time]() {
        if (!settings.isPlaying || settings.mode != PlaybackSettings::Learn) return;
        stopClock();
        play(std::max(time, current.time));
        current.time = std::max(time, current.time);
    });
}

void MidiEngine::silence()
{
    post([this]() { silenceSong(); });
}

SongPosition MidiEngine::position()
{
    const std::lock_guard lock(mutex);
    return publishedPosition;
}

void MidiEngine::stopClock()
{
    current.time = current.at(currentTime);
    current.since = currentTime;
}

Time MidiEngine::timeOf(double seconds) const
{
    const double delay = std::ceil((seconds - current.time) / current.speed * 1e9) + 1; // just after: play() stops before its limit
    return delay < 1e18 ? current.since + Time(delay) : never;
}

void MidiEngine::jump(double time)
{
    silenceSong();
    current.time = time;
    current.since = currentTime;
    nextEvent = std::lower_bound(song->events.begin(), song->events.end(), time,
                                 [](const PlayableSong::Event &event, double time) { return event.seconds < time; }) - song->events.begin();
    nextBeat = std::lower_bound(song->beats.begin(), song->beats.end(), time,
                                [](const PlayableSong::Beat &beat, double time) { return beat.seconds < time; }) - song->beats.begin();
}

// stop the notes started by the song: their "note off" may not be read
void MidiEngine::silenceSong()
{
    release(soundingNotes, pedals);
    hasJumped = true;
}

// Listen: the chosen tracks. Learn and Play: the other ones
bool MidiEngine::isPlayedByTheSong(int track) const
{
    if (settings.mode == PlaybackSettings::Listen) return settings.track == 0 || settings.track - 1 == track;
    return settings.track != 0 && settings.track - 1 != track;
}

static bool isNote(const std::vector<std::uint8_t> &message) { return message.size() == 3 && ((message[0] & 0xf0) == 0x80 || (message[0] & 0xf0) == 0x90); }
static bool isNoteOn(const std::vector<std::uint8_t> &message) { return message.size() == 3 && (message[0] & 0xf0) == 0x90 && message[2] > 0; }
static bool isController(const std::vector<std::uint8_t> &message, int controller) { return message.size() == 3 && (message[0] & 0xf0) == 0xb0 && message[1] == controller; }

void MidiEngine::play(double until)
{
    if (hasJumped) restoreInstruments();
    for (; nextEvent < song->events.size() && song->events[nextEvent].seconds < until; nextEvent++)
    {
        const PlayableSong::Event &event = song->events[nextEvent];
        click(event.seconds);
        const Time when = current.speed > 0 ? timeOf(event.seconds) : currentTime.load();
        if (isPlayedByTheSong(event.track) && (settings.mode == PlaybackSettings::Listen || isNote(event.message))) sendEvent(event, when);
        else if (settings.separateChannels && Instrument().read(event.message) && songChannels.count(event.message[0] & 0x0f)) sendEvent(event, when); // can be in any track
    }
    click(until);
}

void MidiEngine::click(double until)
{
    for (; nextBeat < song->beats.size() && song->beats[nextBeat].seconds < until; nextBeat++)
    {
        const PlayableSong::Beat &beat = song->beats[nextBeat];
        // not the end of the loop: it is often the first beat of the next measure
        if (!output || !settings.isMetronomeOn || !settings.isInLoop(beat.seconds) || (settings.isLoopOn && beat.seconds == settings.loopEnd)) continue;
        const Time when = current.speed > 0 ? timeOf(beat.seconds) : currentTime.load();
        if (output->click(beat.isFirst, float(settings.metronomeVolume), when)) continue;
        const std::uint8_t note = beat.isFirst ? FIRST_BEAT : OTHER_BEAT;
        const std::uint8_t strength = std::uint8_t(std::clamp((beat.isFirst ? 110 : 75) * settings.metronomeVolume, 1., beat.isFirst ? 127. : 105.)); // the first one is always louder
        const std::uint8_t on[3] = {0x90 + PERCUSSION, note, strength}, off[3] = {0x80 + PERCUSSION, note, 0};
        deliver(on, 3, when);
        deliver(off, 3, when); // ignored by the percussion, that always play until the end
    }
}

// send an event of the song, after applying the transposition and the volume chosen by the user
void MidiEngine::sendEvent(const PlayableSong::Event &event, Time when)
{
    Bytes message = event.message;
    const int channel = message[0] & 0x0f;
    if (isNote(message))
    {
        const bool isOn = isNoteOn(message);
        const int note = message[1] + (channel == PERCUSSION ? 0 : settings.transpose);
        if (isOn && !settings.isInLoop(event.seconds)) return; // note offs are always sent
        if (note < 0 || note > 127) return; // does not exist once transposed
        // by default, everything on the first channel, the only one that some digital pianos play. The percussion would be wrong notes.
        const int outputChannel = settings.separateChannels || channel == PERCUSSION ? channel : 0;
        message = {std::uint8_t((isOn ? 0x90 : 0x80) + outputChannel), std::uint8_t(note), message[2]};
    }
    else if (message[0] == 0xF7) // raw bytes: 0xF7 is only a marker of the MIDI file
    {
        message.erase(message.begin());
    }
    else if (isController(message, 7)) // volume
    {
        volumes[channel] = message[2];
        sentVolumes[channel] = channelVolume(channel);
        message[2] = std::uint8_t(sentVolumes[channel]);
    }
    send(message, when);
}

void MidiEngine::send(const Bytes &message, Time when)
{
    if (message.empty()) return;
    const int status = message[0] & 0xf0, channel = message[0] & 0x0f;
    sentInstruments[channel].read(message);
    // remember what silenceSong() will have to stop
    if (isNote(message))
    {
        if (status == 0x90) soundingNotes.insert({channel, message[1]});
        else soundingNotes.erase({channel, message[1]});
    }
    if (isController(message, 64))
    {
        if (message[2] > 0) pedals.insert(channel);
        else pedals.erase(channel);
    }
    deliver(message.data(), message.size(), when);
}

// ---- Instruments and volumes ----

bool MidiEngine::Instrument::read(const Bytes &message)
{
    if (message.size() == 2 && (message[0] & 0xf0) == 0xc0) program = message[1];
    else if (isController(message, 0)) bankHigh = message[2];
    else if (isController(message, 32)) bankLow = message[2];
    else return false;
    return true;
}

// After a jump, the instruments and the volumes chosen before the current time have not been read
void MidiEngine::restoreInstruments()
{
    hasJumped = false;

    songChannels.clear();
    for (const PlayableSong::Event &event : song->events)
        if (isPlayedByTheSong(event.track) && isNoteOn(event.message)) songChannels.insert(event.message[0] & 0x0f);

    // Learn and Play, without separate channels: the instrument of the first channel is the one of the player
    const bool isListening = settings.mode == PlaybackSettings::Listen;
    if (!isListening && !settings.separateChannels) return;

    std::array<Instrument, 16> instruments;
    for (std::size_t i = 0; i < nextEvent; i++)
    {
        const PlayableSong::Event &event = song->events[i];
        const int channel = event.message[0] & 0x0f;
        if (instruments[channel].read(event.message)) continue;
        if (isListening && isPlayedByTheSong(event.track) && isController(event.message, 7)) volumes[channel] = event.message[2]; // sent by step()
    }
    for (int channel = 0; channel < 16; channel++)
        if (isListening || songChannels.count(channel)) sendInstrument(channel, instruments[channel]);
}

// only sends what the device does not know yet
void MidiEngine::sendInstrument(int channel, const Instrument &instrument)
{
    const Instrument sent = sentInstruments[channel];
    const auto isKnown = [](int wanted, int sent) { return wanted == sent || (wanted == -1 && sent <= 0); }; // 0 is the default value
    if (isKnown(instrument.bankHigh, sent.bankHigh) && isKnown(instrument.bankLow, sent.bankLow) && isKnown(instrument.program, sent.program)) return;
    const auto value = [](int wanted) { return std::uint8_t(std::max(wanted, 0)); };
    if (!isKnown(instrument.bankHigh, sent.bankHigh)) send({std::uint8_t(0xb0 + channel), 0, value(instrument.bankHigh)}, currentTime);
    if (!isKnown(instrument.bankLow, sent.bankLow)) send({std::uint8_t(0xb0 + channel), 32, value(instrument.bankLow)}, currentTime);
    send({std::uint8_t(0xc0 + channel), value(instrument.program)}, currentTime); // the bank is only used by the next program
}

void MidiEngine::forgetDevice()
{
    post([this]() {
        sentInstruments.fill(Instrument());
        hasJumped = true;
        sentVolumes.fill(-1);
        if (!settings.hasDevice) return;
        for (int channel = 0; channel < 16; channel++) sendVolume(channel);
    });
}

int MidiEngine::channelVolume(int channel) const
{
    return std::clamp(int(volumes[channel] * settings.volume), 0, 127);
}

// They are sent one by one: sending the 16 channels at each step of the slider would fill the MIDI cable
// (3125 bytes/s) and delay the notes.
int MidiEngine::findNewVolume() const
{
    for (int channel = 0; channel < 16; channel++) if (sentVolumes[channel] != channelVolume(channel)) return channel;
    return -1;
}

void MidiEngine::sendVolume(int channel)
{
    sentVolumes[channel] = channelVolume(channel);
    send({std::uint8_t(0xb0 + channel), 7, std::uint8_t(sentVolumes[channel])}, currentTime);
    nextVolume = currentTime + VOLUME_PERIOD;
}
