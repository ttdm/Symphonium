#include "midiengine.h"

#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <future>

#ifdef _WIN32
#define NOMINMAX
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

MidiEngine::MidiEngine() : waker(std::make_unique<Waker>()) {}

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
        release(forwardedNotes, forwardedPedals);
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
    std::vector<std::function<void()>> newCommands;
    std::vector<NoteEvent> newEvents;
    {
        const std::lock_guard lock(mutex);
        newCommands.swap(commands);
        newEvents.swap(received);
    }
    for (NoteEvent &event : newEvents) // first: a key must be heard as soon as possible
    {
        event.isEcho = event.source == Source::Keyboard && isEcho(event);
        if (isForwarding && event.source == Source::Keyboard && !event.isEcho) forward(event);
    }
    if (!newEvents.empty())
    {
        const std::lock_guard lock(mutex);
        events.insert(events.end(), newEvents.begin(), newEvents.end());
        if (isRecording) recording.insert(recording.end(), newEvents.begin(), newEvents.end());
    }
    for (const auto &command : newCommands) command();
    return never;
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
        received.push_back(event);
    }
    wake();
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
    deliver(message.data, message.size, event.time);
}

void MidiEngine::setForwarding(bool on)
{
    post([this, on]() {
        if (isForwarding && !on) release(forwardedNotes, forwardedPedals); // their "note off" will not be forwarded
        isForwarding = on;
    });
}

// ---- Output ----

void MidiEngine::setOutput(SoundOutput *newOutput)
{
    sync([this, newOutput]() {
        release(forwardedNotes, forwardedPedals);
        output = newOutput;
    });
}

void MidiEngine::send(const Bytes &message)
{
    post([this, message]() { deliver(message.data(), message.size(), currentTime); });
}

void MidiEngine::releaseForwarded()
{
    post([this]() { release(forwardedNotes, forwardedPedals); });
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
