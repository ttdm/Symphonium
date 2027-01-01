// The thread that plays the song and talks to the MIDI output. Most of the tests do without the thread, and choose the time.
#include "midiengine.h"
#include "testsupport.h"

#include <random>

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

using SongPointer = std::shared_ptr<const PlayableSong>;

static SongPointer makeSong(std::vector<PlayableSong::Event> events, double duration)
{
    auto song = std::make_shared<PlayableSong>();
    std::stable_sort(events.begin(), events.end(), [](const auto &a, const auto &b) { return a.seconds < b.seconds; });
    song->events = std::move(events);
    song->duration = duration;
    return song;
}

// Notes of 0.15 s every 0.1 s on two tracks and channels, one of them for the percussion, and a pedal
static SongPointer busySong(int first = 40)
{
    std::vector<PlayableSong::Event> events;
    for (int i = 0; i < 40; i++)
    {
        const int track = i % 2;
        const unsigned char channel = track ? 9 : 2, note = first + i;
        events.push_back({i * 0.1, track, {(unsigned char)(0x90 + channel), note, 80}});
        events.push_back({i * 0.1 + 0.15, track, {(unsigned char)(0x80 + channel), note, 0}});
    }
    events.push_back({0.5, 0, {0xb2, 64, 127}});
    events.push_back({3.5, 0, {0xb2, 64, 0}});
    events.push_back({0.2, 0, {0xc2, 33}});
    events.push_back({0.3, 0, {0xb2, 7, 90}});
    return makeSong(events, 4.05);
}

// 4 measures of 4 beats, one every 0.5 s, without any note
static SongPointer beatsOnly()
{
    auto song = std::make_shared<PlayableSong>();
    for (int i = 0; i < 16; i++) song->beats.push_back({i * 0.5, i % 4 == 0});
    song->duration = 8;
    return song;
}

class ClickOutput : public FakeOutput
{
public:
    bool click(bool first, float, Time when) noexcept override { clicks << (first ? "FIRST " : "") + QString::number(double(when) / ms, 'f', 0); return true; }
    QStringList clicks; // times in ms
};

static PlaybackSettings playing()
{
    PlaybackSettings settings;
    settings.isPlaying = true;
    return settings;
}

// Like the thread, but without waiting. Returns the number of steps
static int run(MidiEngine &engine, Time &time, Time end)
{
    int steps = 0;
    for (Time next = engine.step(time); next <= end; next = engine.step(time), steps++) time = next;
    time = end;
    engine.step(time);
    return steps;
}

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

    void keysHaveTheirOwnVolume()
    {
        FakeOutput output;
        MidiEngine engine;
        engine.setOutput(&output);
        engine.setForwarding(true, 1.5);
        receive(engine, {0x90, 60, 40});
        receive(engine, {0x90, 62, 100}); // at most 127
        receive(engine, {0x90, 60, 0});
        receive(engine, {0xb0, 64, 50});
        engine.setForwarding(true, 0);
        receive(engine, {0x90, 64, 40}); // 0 would be a note off
        QCOMPARE(output.messages(), std::vector<MidiMsg>({{0x90, 60, 60}, {0x90, 62, 127}, {0x90, 60, 0}, {0xb0, 64, 50}, {0x90, 64, 1}}));
        QCOMPARE(int(engine.takeEvents()[0].message.data[2]), 40); // the one that is displayed and recorded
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
        engine.setOutput(&output);
        const MidiMsg gmReset = {0xF0, 0x7E, 0x7F, 0x09, 0x01, 0xF7};
        engine.setSong(makeSong({{0, 0, gmReset}, {0, 0, {0xc0, 5}}}, 1), 0, 1);
        engine.setPlayback(playing());
        engine.step(1 * ms);
        QCOMPARE(output.messages(), std::vector<MidiMsg>({gmReset, {0xc0, 5}}));
    }

    // ---- Song ----

    void notesAreSentOnTime_data()
    {
        QTest::addColumn<double>("speed");
        for (double speed : {0.01, 0.37, 1., 5.}) QTest::addRow("%g", speed) << speed;
    }
    void notesAreSentOnTime()
    {
        QFETCH(double, speed);
        FakeOutput output;
        MidiEngine engine;
        Time time = 123456789;
        engine.step(time);
        engine.setOutput(&output);
        engine.setSong(makeSong({{0, 0, {0x90, 60, 80}}, {1. / 3, 0, {0x80, 60, 0}}, {1. / 3, 0, {0x90, 62, 80}}, {2, 0, {0x80, 62, 0}}}, 2), -0.5, 1);
        PlaybackSettings settings = playing();
        settings.speed = speed;
        settings.pause = 1;
        engine.setPlayback(settings);
        const Time start = time;
        const int steps = run(engine, time, start + Time(2.9e9 / speed));
        QVERIFY2(steps < 10, qPrintable(QString::number(steps))); // sleeps until the next event
        const auto sent = output.sent();
        QCOMPARE(output.messages(), std::vector<MidiMsg>({{0x90, 60, 80}, {0x80, 60, 0}, {0x90, 62, 80}, {0x80, 62, 0}}));
        const double expected[] = {0.5, 0.5 + 1. / 3, 0.5 + 1. / 3, 2.5};
        for (int i = 0; i < 4; i++) QVERIFY(std::abs(sent[i].when - start - expected[i] * 1e9 / speed) < 10);
        QVERIFY(std::abs(engine.position().at(time) - 2.4) < 1e-6);
    }

    void speedChangesWithoutAJump()
    {
        MidiEngine engine;
        engine.setSong(busySong(), 0, 1);
        PlaybackSettings settings = playing();
        engine.setPlayback(settings);
        engine.step(1000 * ms);
        settings.speed = 0.5;
        engine.setPlayback(settings);
        QVERIFY(std::abs(engine.position().at(1000 * ms) - 1) < 1e-9);
        engine.step(2000 * ms);
        QVERIFY(std::abs(engine.position().at(2000 * ms) - 1.5) < 1e-9);
        settings.isPlaying = false;
        engine.setPlayback(settings);
        engine.step(9000 * ms);
        QVERIFY(std::abs(engine.position().at(9500 * ms) - 1.5) < 1e-9);
    }

    void songRestarts_data()
    {
        QTest::addColumn<bool>("isLoopOn");
        QTest::addColumn<double>("period");
        QTest::newRow("song") << false << 4.05 + 0.5;
        QTest::newRow("loop") << true << 1. + 0.5;
    }
    void songRestarts()
    {
        QFETCH(bool, isLoopOn);
        QFETCH(double, period);
        FakeOutput output;
        MidiEngine engine;
        engine.setOutput(&output);
        PlaybackSettings settings = playing();
        settings.pause = 0.5;
        settings.isLoopOn = isLoopOn;
        settings.loopBegin = 1;
        settings.loopEnd = 2;
        engine.setPlayback(settings);
        engine.setSong(busySong(), isLoopOn ? 0.75 : -0.25, 1);
        Time time = 0;
        run(engine, time, Time(period * 3.5e9));
        QCOMPARE(engine.position().restarts, 3);
        std::vector<Time> times; // of a note that is in both parts
        for (const auto &each : output.sent()) if (isNoteOn(each.message) && each.message[1] == 55) times.push_back(each.when);
        QVERIFY(times.size() >= 3);
        for (size_t i = 1; i < times.size(); i++) QVERIFY(std::abs(times[i] - times[i - 1] - period * 1e9) < 100);
        std::set<int> notes;
        for (const MidiMsg &message : output.messages()) if (isNoteOn(message)) notes.insert(message[1]);
        QCOMPARE(notes.size(), size_t(isLoopOn ? 11 : 40));
    }

    void emptySongDoesNotKeepTheThreadBusy()
    {
        MidiEngine engine;
        engine.setPlayback(playing()); // no pause between the repeats either
        Time time = 0;
        QVERIFY(run(engine, time, 100 * ms) <= 101);
    }

    void jumpIsNumbered()
    {
        MidiEngine engine;
        engine.setSong(busySong(), 0, 1);
        engine.setPlayback(playing());
        engine.step(300 * ms);
        engine.jumpTo(2, 2);
        QCOMPARE(engine.position().jump, 2);
        QCOMPARE(engine.position().at(300 * ms), 2.);
    }

    void metronome()
    {
        ClickOutput output;
        MidiEngine engine;
        engine.setOutput(&output);
        engine.setSong(beatsOnly(), 0, 1);
        PlaybackSettings settings = playing();
        Time time = 0;
        const auto clicksUntil = [&](Time end) {
            output.clicks.clear();
            engine.setPlayback(settings);
            run(engine, time, end * ms);
            return output.clicks;
        };
        QCOMPARE(clicksUntil(1200), QStringList()); // off
        settings.isMetronomeOn = true;
        QCOMPARE(clicksUntil(2600), QStringList({"1500", "FIRST 2000", "2500"}));
        settings.speed = 0.5; // from 2.6 s in the song
        QCOMPARE(clicksUntil(5500), QStringList({"3400", "4400", "FIRST 5400"}));
        settings.speed = 1;
        engine.jumpTo(5.9, 2);
        QCOMPARE(clicksUntil(6200), QStringList({"FIRST 5600", "6100"}));

        // a loop on the second measure: its end is not counted twice
        settings.isLoopOn = true;
        settings.loopBegin = 2;
        settings.loopEnd = 4;
        engine.jumpTo(2, 3);
        QCOMPARE(clicksUntil(8750), QStringList({"FIRST 6200", "6700", "7200", "7700", "FIRST 8200", "8700"}));
        settings.isPlaying = false;
        QCOMPARE(clicksUntil(10000), QStringList());

        // Learn: it waits for the player
        settings = playing();
        settings.isMetronomeOn = true;
        settings.mode = PlaybackSettings::Learn;
        engine.jumpTo(0.1, 4);
        QCOMPARE(clicksUntil(11000), QStringList());
        engine.advanceTo(0.6);
        QCOMPARE(output.clicks.size(), 1);
    }

    // an output that has no sound of its own for it plays it with the percussion
    void metronomeOfADevice()
    {
        FakeOutput output;
        MidiEngine engine;
        engine.setOutput(&output);
        engine.setSong(beatsOnly(), 0, 1);
        PlaybackSettings settings = playing();
        settings.isMetronomeOn = true;
        engine.setPlayback(settings);
        Time time = 0;
        run(engine, time, 1800 * ms);
        QCOMPARE(notesOn(output.messages()), (std::map<int, int>({{76, 1}, {77, 3}})));
        QVERIFY(sounding(output.messages()).empty());
        for (const MidiMsg &message : output.messages()) QCOMPARE(message[0] & 0x0f, 9);
    }

    // it has its own volume, and its first beat always stands out
    void volumeOfTheMetronome()
    {
        int previousFirst = 0, previousOther = 0;
        for (const double volume : {0.4, 1., 1.7})
        {
            FakeOutput output;
            MidiEngine engine;
            engine.setOutput(&output);
            engine.setSong(beatsOnly(), 0, 1);
            PlaybackSettings settings = playing();
            settings.isMetronomeOn = true;
            settings.metronomeVolume = volume;
            settings.volume = 0.1; // of the song
            engine.setPlayback(settings);
            Time time = 0;
            run(engine, time, 1800 * ms);
            int first = 0, other = 0;
            for (const MidiMsg &message : output.messages()) if ((message[0] & 0xf0) == 0x90) (message[1] == 76 ? first : other) = message[2];
            QVERIFY(first > previousFirst && other > previousOther && first > other && first <= 127);
            previousFirst = first;
            previousOther = other;
        }
    }

    void learnModeOnlyGoesWhereItIsTold()
    {
        FakeOutput output;
        MidiEngine engine;
        engine.setOutput(&output);
        PlaybackSettings settings = playing();
        settings.mode = PlaybackSettings::Learn;
        settings.track = 2;
        engine.setPlayback(settings);
        engine.setSong(busySong(), 0, 1);
        engine.step(1000 * ms);
        QVERIFY(notesOn(output.messages()).empty());
        engine.advanceTo(0.2);
        QCOMPARE(notesOn(output.messages()), (std::map<int, int>({{40, 1}}))); // the next one is exactly at 0.2
        engine.advanceTo(0.1); // never backwards
        engine.advanceTo(0.21);
        QCOMPARE(notesOn(output.messages()), (std::map<int, int>({{40, 1}, {42, 1}})));
    }

    void volumesAreSpacedOut()
    {
        FakeOutput output;
        MidiEngine engine;
        PlaybackSettings settings;
        settings.hasDevice = true;
        engine.setPlayback(settings);
        engine.setOutput(&output);
        engine.forgetDevice(); // all at once, for a new device
        QCOMPARE(output.messages().size(), size_t(16));
        for (int i = 1; i <= 50; i++)
        {
            settings.volume = 1 + i / 100.;
            engine.setPlayback(settings);
        }
        QCOMPARE(output.messages().size(), size_t(16));
        Time time = 0;
        run(engine, time, 40 * ms);
        QCOMPARE(output.messages().size(), size_t(26)); // one every 4 ms
        run(engine, time, 1000 * ms);
        QCOMPARE(output.messages().size(), size_t(32));
        for (size_t i = 16; i < 32; i++) QCOMPARE(output.messages()[i][2], (unsigned char)96);
        QCOMPARE(engine.step(time), MidiEngine::never);
    }

    // Anything can happen while notes are playing: whatever the order, no note stays on
    void noNoteIsStuck_data()
    {
        QTest::addColumn<bool>("isThreadUsed");
        QTest::newRow("without the thread") << false;
        QTest::newRow("with the thread") << true;
    }
    void noNoteIsStuck()
    {
        QFETCH(bool, isThreadUsed);
        for (int seed = 0; seed < (isThreadUsed ? 20 : 300); seed++)
        {
            std::mt19937 random(seed);
            const auto pick = [&random](int count) { return int(random() % unsigned(count)); };
            FakeOutput outputs[2];
            MidiEngine engine;
            if (isThreadUsed) engine.start();
            int used = 0, jumps = 1, first = 40;
            engine.setOutput(&outputs[used]);
            engine.setSong(busySong(), 0, jumps);
            PlaybackSettings settings = playing();
            settings.hasDevice = true;
            settings.speed = 5;
            Time time = 0;
            for (int i = 0; i < 150; i++)
            {
                switch (pick(15))
                {
                case 0: engine.jumpTo(pick(450) / 100. - 0.2, ++jumps); break;
                case 1: settings.isLoopOn = !settings.isLoopOn; settings.loopBegin = pick(3); settings.loopEnd = settings.loopBegin + 1; break;
                case 2: settings.speed = 0.1 + pick(100) / 10.; break;
                case 3: settings.transpose = pick(101) - 50; break;
                case 4: settings.volume = pick(300) / 100.; break;
                case 5: settings.track = pick(3); break;
                case 6: settings.mode = pick(3); break;
                case 7: settings.separateChannels = !settings.separateChannels; break;
                case 8: settings.isPlaying = !settings.isPlaying; break;
                case 9: first = 30 + pick(20); engine.setSong(busySong(first), 0, ++jumps); break;
                case 10: engine.silence(); break;
                case 11: engine.advanceTo(pick(450) / 100.); break;
                case 12: receive(engine, {(unsigned char)(0x95 + pick(3)), (unsigned char)(60 + pick(5)), (unsigned char)(pick(2) * 80)}); break;
                case 13: engine.setForwarding(pick(2)); break;
                case 14:
                    used = 1 - used;
                    engine.setOutput(&outputs[used]);
                    engine.forgetDevice();
                    QVERIFY2(sounding(outputs[1 - used].messages()).empty(), qPrintable(QString("output changed, seed %1").arg(seed)));
                    break;
                }
                engine.setPlayback(settings);
                if (isThreadUsed) QThread::usleep(pick(300));
                else
                {
                    run(engine, time, time + pick(60) * ms);
                    // what the song plays is what it should play now, not something that was forgotten
                    const double position = engine.position().at(time);
                    for (int key : sounding(outputs[used].messages()))
                    {
                        const int channel = key / 128, number = key % 128 - first - (channel == 9 ? 0 : settings.transpose);
                        if (channel >= 5 && channel <= 7) continue; // the keyboard
                        QVERIFY2(position > number * 0.1 - 1e-6 && position < number * 0.1 + 0.15 + 1e-6,
                                 qPrintable(QString("seed %1, step %2: note %3 at %4 s").arg(seed).arg(i).arg(number).arg(position)));
                    }
                }
            }
            engine.stop();
            for (const FakeOutput &output : outputs)
            {
                QVERIFY2(sounding(output.messages()).empty(), qPrintable(QString("seed %1").arg(seed)));
                std::map<int, int> pedals;
                for (const MidiMsg &message : output.messages()) if (message.size() == 3 && (message[0] & 0xf0) == 0xb0 && message[1] == 64) pedals[message[0]] = message[2];
                for (const auto &[channel, value] : pedals) QCOMPARE(value, 0);
            }
        }
    }

    // ---- With the real thread ----

    void threadIsOnTime()
    {
        FakeOutput output;
        MidiEngine engine;
        engine.start();
        engine.setOutput(&output);
        engine.setSong(busySong(), 0, 1);
        PlaybackSettings settings = playing();
        settings.speed = 4;
        engine.setPlayback(settings);
        QTRY_COMPARE(notesOn(output.messages()).size(), size_t(40));
        std::vector<Time> delays;
        for (const auto &each : output.sent())
        {
            QVERIFY(each.real >= each.when);
            delays.push_back(each.real - each.when);
        }
        std::sort(delays.begin(), delays.end());
        const double median = delays[delays.size() / 2] / 1e6;
        qInfo("median delay: %.3f ms", median);
#ifdef Q_OS_MACOS
        const double limit = 30; // the virtual Macs of GitHub are late by more than 10 ms
#else
        const double limit = 5; // on Windows, a usual timer would be late by 8 ms on average
#endif
        QVERIFY(median < limit);
    }

    void onlyTheThreadUsesTheOutput()
    {
        FakeOutput output, other;
        MidiEngine engine;
        engine.start();
        engine.setOutput(&output);
        engine.setForwarding(true);
        engine.setSong(busySong(), 0, 0);
        engine.setPlayback(playing());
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
            engine.jumpTo(0, 1);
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
