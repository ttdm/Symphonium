// Fake RtMidi used by the tests: the ports are lists of names, the messages sent are recorded.
#ifndef RTMIDI_H
#define RTMIDI_H

#include <deque>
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
    int openedPort = -1;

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
    std::deque<MidiMsg> queue;

    explicit RtMidiIn(Api = UNSPECIFIED) { instance = this; }
    ~RtMidiIn() { instance = nullptr; }
    double getMessage(MidiMsg *message)
    {
        message->clear();
        if (!queue.empty()) { *message = queue.front(); queue.pop_front(); }
        return 0;
    }
};

class RtMidiOut : public FakePort<1>
{
public:
    static inline RtMidiOut *instance = nullptr;
    std::vector<MidiMsg> sent;

    explicit RtMidiOut(Api = UNSPECIFIED) { instance = this; }
    ~RtMidiOut() { instance = nullptr; }
    void sendMessage(const MidiMsg *message) { sent.push_back(*message); }
};

#endif
