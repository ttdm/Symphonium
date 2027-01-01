// The thread that talks to the MIDI output. Most of the tests do without the thread, and choose the time.
#include "midiengine.h"
#include "testsupport.h"

static constexpr Time ms = 1'000'000;

class FakeOutput : public SoundOutput
{
public:
    struct Sent { MidiMsg message; Time when, real; };

    void send(const MidiMessage &message, Time when) noexcept override { add(MidiMsg(message.data, message.data + message.size), when); }
    void sendSysEx(const std::uint8_t *data, std::size_t size) noexcept override { add(MidiMsg(data, data + size), 0); }
    void silence() noexcept override { silences++; }
    Time latency() const noexcept override { return -1; }

    std::vector<Sent> sent() const { const std::lock_guard lock(mutex); return list; }
    std::vector<MidiMsg> messages() const
    {
        std::vector<MidiMsg> result;
        for (const Sent &each : sent()) result.push_back(each.message);
        return result;
    }
    std::atomic<int> silences{0};
    std::atomic<std::thread::id> caller; // of the last message

private:
    void add(MidiMsg message, Time when)
    {
        const std::lock_guard lock(mutex);
        list.push_back({std::move(message), when, now()});
        caller = std::this_thread::get_id();
    }
    mutable std::mutex mutex;
    std::vector<Sent> list;
};

static void receive(MidiEngine &engine, const MidiMsg &message, Source source = Source::Keyboard) { engine.receive(message.data(), message.size(), source); }

class TestEngine : public QObject
{
    Q_OBJECT

private slots:
    void keyboardIsForwardedOnDemand()
    {
        FakeOutput output;
        MidiEngine engine;
        engine.setOutput(&output);
        engine.step(5 * ms);
        receive(engine, {0x90, 60, 80});
        QVERIFY(output.messages().empty());
        engine.setForwarding(true);
        receive(engine, {0x91, 62, 81});
        QCOMPARE(output.messages(), std::vector<MidiMsg>({{0x91, 62, 81}}));
        QCOMPARE(output.sent()[0].when, 5 * ms);
        QCOMPARE(engine.takeEvents().size(), size_t(2)); // displayed in both cases
        QVERIFY(engine.takeEvents().empty());
    }

    void soundsAreNeverForwarded()
    {
        FakeOutput output;
        MidiEngine engine;
        engine.setOutput(&output);
        engine.setForwarding(true);
        receive(engine, {0x90, 60, 80}, Source::Audio);
        QVERIFY(output.messages().empty());
        const std::vector<NoteEvent> events = engine.takeEvents();
        QCOMPARE(events.size(), size_t(1));
        QVERIFY(events[0].source == Source::Audio);
    }

    void recordingIsSeparateFromTheDisplay()
    {
        MidiEngine engine;
        engine.step(1 * ms);
        receive(engine, {0x90, 60, 80});
        engine.setRecording(true);
        engine.step(2 * ms);
        receive(engine, {0x80, 60, 0});
        QCOMPARE(engine.takeEvents().size(), size_t(2));
        const std::vector<NoteEvent> recording = engine.takeRecording();
        QCOMPARE(recording.size(), size_t(1));
        QCOMPARE(recording[0].time, 2 * ms);
        engine.setRecording(false);
        receive(engine, {0x90, 60, 80});
        QVERIFY(engine.takeRecording().empty());
    }

    void echoIsRecognizedByItsDelay_data()
    {
        QTest::addColumn<int>("delay");
        QTest::addColumn<bool>("isEcho");
        QTest::newRow("at once") << 0 << true;
        QTest::newRow("slow device") << 25 << true;
        QTest::newRow("repeated key") << 35 << false;
    }
    void echoIsRecognizedByItsDelay()
    {
        QFETCH(int, delay);
        QFETCH(bool, isEcho);
        FakeOutput output;
        MidiEngine engine;
        engine.setOutput(&output);
        engine.setForwarding(true);
        receive(engine, {0x90, 60, 80});
        engine.step(delay * ms);
        receive(engine, {0x90, 60, 80});
        QCOMPARE(engine.takeEvents()[1].isEcho, isEcho);
        QCOMPARE(output.messages().size(), size_t(isEcho ? 1 : 2));
    }

    void loopIsCut() // "Midi Through" as input and output
    {
        FakeOutput output;
        MidiEngine engine;
        engine.setOutput(&output);
        engine.setForwarding(true);
        receive(engine, {0x90, 60, 80});
        for (int i = 0; i < 100; i++)
        {
            engine.step((i + 1) * ms);
            const auto sent = output.messages();
            if (sent.size() > size_t(i)) receive(engine, sent[i]);
        }
        QCOMPARE(output.messages().size(), size_t(1));
    }

    void forwardedNotesAreReleased_data()
    {
        QTest::addColumn<QString>("action");
        for (const char *action : {"not forwarded anymore", "other output", "other keyboard", "stop"}) QTest::newRow(action) << QString(action);
    }
    void forwardedNotesAreReleased()
    {
        QFETCH(QString, action);
        FakeOutput output, other;
        MidiEngine engine;
        engine.setOutput(&output);
        engine.setForwarding(true);
        receive(engine, {0x93, 60, 80});
        receive(engine, {0xb3, 64, 127});
        receive(engine, {0x93, 62, 80});
        receive(engine, {0x93, 62, 0});
        if (action == "not forwarded anymore") engine.setForwarding(false);
        if (action == "other output") engine.setOutput(&other);
        if (action == "other keyboard") engine.releaseForwarded();
        if (action == "stop") engine.stop();
        const auto sent = output.messages();
        QVERIFY(sounding(sent).empty());
        QCOMPARE(sent.size(), size_t(6)); // nothing for the key that was already released
        QCOMPARE(sent.back(), MidiMsg({0xb3, 64, 0}));
        QVERIFY(other.messages().empty());
    }

    void longMessagesAreSentEntirely()
    {
        FakeOutput output;
        MidiEngine engine;
        engine.send({255}); // no output yet
        engine.setOutput(&output);
        const MidiMsg gmReset = {0xF0, 0x7E, 0x7F, 0x09, 0x01, 0xF7};
        engine.send(gmReset);
        engine.send({0xc0, 5});
        QCOMPARE(output.messages(), std::vector<MidiMsg>({gmReset, {0xc0, 5}}));
    }

    // ---- With the real thread ----

    void onlyTheThreadUsesTheOutput()
    {
        FakeOutput output, other;
        MidiEngine engine;
        engine.start();
        engine.setOutput(&output);
        engine.setForwarding(true);
        std::thread::id id;
        engine.sync([&]() { id = std::this_thread::get_id(); });
        QVERIFY(id != std::this_thread::get_id());

        // a keyboard, the window and a display at the same time
        std::atomic<bool> isOver{false};
        std::thread keyboard([&]() {
            for (int i = 0; i < 2000; i++)
            {
                receive(engine, {0x90, (unsigned char)(i % 128), 80});
                receive(engine, {0x80, (unsigned char)(i % 128), 0});
            }
            isOver = true;
        });
        size_t events = 0;
        while (!isOver)
        {
            engine.send({0xb0, 7, 100});
            engine.setOutput(&other);
            engine.setOutput(&output);
            events += engine.takeEvents().size();
        }
        keyboard.join();
        engine.stop();
        events += engine.takeEvents().size();
        QCOMPARE(events, size_t(4000));
        QVERIFY(sounding(output.messages()).empty());
        QVERIFY(sounding(other.messages()).empty());
        QVERIFY(output.caller.load() == id);
        QVERIFY(other.caller.load() == id || other.messages().empty());
    }

    void stopDoesNotHang()
    {
        for (int i = 0; i < 200; i++)
        {
            FakeOutput output;
            MidiEngine engine;
            engine.start();
            engine.setOutput(&output);
            if (i % 2) engine.setForwarding(true);
            receive(engine, {0x90, 60, 80});
            engine.stop();
            QVERIFY(sounding(output.messages()).empty());
            if (i % 3 == 0) engine.start(); // stopped by the destructor
        }
    }
};

QTEST_MAIN(TestEngine)
#include "tst_engine.moc"
