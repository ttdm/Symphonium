// Fake RtMidi used by the tests: the ports are lists of names, the messages sent are recorded.
// The output is used by the MIDI engine, in its thread, while the tests read what it sent.
#ifndef RTMIDI_H
#define RTMIDI_H

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

struct RtMidiError { void printMessage() const {} };
typedef std::vector<unsigned char> MidiMsg;

class RtMidi
{
public:
    enum Api { UNSPECIFIED, FAKE, RTMIDI_DUMMY };
    static void getCompiledApi(std::vector<Api> &apis) { apis = {FAKE, RTMIDI_DUMMY}; }
};

template <int Direction> class FakePort : public RtMidi
{
public:
    static inline std::vector<std::string> ports;
    std::atomic<int> openedPort{-1};

    unsigned int getPortCount() { return ports.size(); }
    std::string getPortName(unsigned int i = 0) { return i < ports.size() ? ports[i] : ""; } // like ALSA
    void openPort(unsigned int i = 0)
    {
        if (i >= ports.size()) throw RtMidiError();
        if (openedPort == -1) openedPort = i; // like RtMidi, opening twice is ignored
    }
    void closePort() { openedPort = -1; }
    bool isPortOpen() const { return openedPort != -1; }
};

class RtMidiIn : public FakePort<0>
{
public:
    static inline RtMidiIn *instance = nullptr; // the one created by the application
    typedef void (*Callback)(double, MidiMsg *, void *);

    explicit RtMidiIn(Api = UNSPECIFIED) { instance = this; }
    ~RtMidiIn() { instance = nullptr; }
    void setCallback(Callback function, void *data) { callback = function; callbackData = data; }
    void receive(MidiMsg message) { callback(0, &message, callbackData); } // like when a key is pressed

    void *callbackData = nullptr;

private:
    Callback callback = nullptr;
};

class RtMidiOut : public FakePort<1>
{
public:
    static inline std::atomic<RtMidiOut *> instance{nullptr};
    static std::vector<MidiMsg> sent() { const std::lock_guard lock(mutex); return messages; }
    static void clearSent() { const std::lock_guard lock(mutex); messages.clear(); }

    explicit RtMidiOut(Api = UNSPECIFIED) { instance = this; clearSent(); }
    ~RtMidiOut() { instance = nullptr; }
    void sendMessage(const unsigned char *message, size_t size) { const std::lock_guard lock(mutex); messages.emplace_back(message, message + size); }

private:
    static inline std::mutex mutex;
    static inline std::vector<MidiMsg> messages;
};

#endif
