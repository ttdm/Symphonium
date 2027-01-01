// What the player does, cut into takes. The engine runs without its thread: the tests choose the time.
#include "recorder.h"
#include "testsupport.h"

static constexpr Time ms = 1'000'000;

class TestRecorder : public QObject
{
    Q_OBJECT

    std::unique_ptr<MidiEngine> engine;
    Recorder recorder;
    PlaybackSettings settings;
    SharedNotes notes;
    double duration = 0;
    Time time = 0;
    int jump = 0;

    // One note per half second, from 1 s: 60, 61, 62...
    void prepare(int count, std::function<void(PlaybackSettings &)> change = {})
    {
        engine = std::make_unique<MidiEngine>();
        recorder = Recorder();
        settings = PlaybackSettings();
        settings.isPlaying = true;
        settings.mode = PlaybackSettings::Play;
        settings.pause = 2;
        if (change) change(settings);
        SongNotes all;
        for (int i = 0; i < count; i++) all.push_back({0, 60 + i, 1 + i * 0.5, 1.4 + i * 0.5});
        duration = all.back().end;
        notes = std::make_shared<SongNotes>(all);
        time = 0;
        jump = 0;
        auto song = std::make_shared<PlayableSong>();
        song->duration = duration;
        engine->setRecording(true);
        engine->setPlayback(settings);
        seek(0, song);
    }
    void seek(double to, std::shared_ptr<const PlayableSong> song = nullptr)
    {
        collect();
        recorder.stop(position());
        jump++;
        if (song) engine->setSong(song, to, jump);
        else engine->jumpTo(to, jump);
        recorder.start(notes, duration, settings, jump, to);
    }
    void change(std::function<void(PlaybackSettings &)> how)
    {
        how(settings);
        engine->setPlayback(settings);
    }
    double position() { return engine->position().at(time); }
    void collect()
    {
        const SongPosition position = engine->position();
        for (const NoteEvent &event : engine->takeRecording()) recorder.add(event);
        recorder.follow(position, position.at(time));
    }
    void wait(double seconds)
    {
        for (const Time end = time + std::llround(seconds * 1e9); time < end;)
        {
            time = std::min(end, time + 4 * ms);
            engine->step(time);
            collect();
        }
    }
    void send(const MidiMsg &message) { engine->receive(message.data(), message.size()); }
    void press(int pitch, int level = 80) { send({0x90, (unsigned char)pitch, (unsigned char)level}); }
    void release(int pitch) { send({0x80, (unsigned char)pitch, 0}); }
    static std::vector<int> pitches(const Take &take)
    {
        std::vector<int> result;
        for (const PlayedNote &note : take.played) result.push_back(note.pitch);
        return result;
    }
    // Press a key at each time, in real seconds from now, then go until "end"
    void playAt(const std::vector<std::pair<double, int>> &presses, double end)
    {
        double now = 0;
        for (const auto &[when, pitch] : presses)
        {
            wait(when - now);
            now = when;
            press(pitch);
        }
        wait(end - now);
    }

private slots:
    void wholeSong()
    {
        prepare(3); // the last note ends at 2.4 s, the song restarts at 3.4 s
        wait(1.02);
        press(60, 33);
        wait(0.3);
        release(60);
        playAt({{0.2, 61}, {0.7, 62}}, 1);
        QVERIFY(recorder.takeFinished().empty());
        wait(2);
        const std::vector<RecordedTake> finished = recorder.takeFinished();
        QCOMPARE(finished.size(), size_t(1));
        const Take &take = finished[0].take;
        QCOMPARE(finished[0].reason, TakeEnd::SongEnd);
        QVERIFY(!take.isInterrupted);
        QCOMPARE(pitches(take), (std::vector<int>{60, 61, 62}));
        QVERIFY(std::abs(take.played[0].time - 1.02) < 1e-6);
        QVERIFY(std::abs(take.played[0].end - 1.32) < 1e-6);
        QCOMPARE(take.played[0].level, 33.f);
        QCOMPARE(take.track, -1);
        const ReviewSummary summary = summarize(take, *reviewTake(take));
        QCOMPARE(summary.correct, 3);
        QCOMPARE(summary.onTime, 3);
    }

    void speedChange()
    {
        prepare(6);
        change([](PlaybackSettings &s) { s.speed = 0.5; });
        playAt({{2, 60}}, 2);
        change([](PlaybackSettings &s) { s.speed = 2; });
        playAt({{0.3, 61}}, 4);
        const std::vector<RecordedTake> finished = recorder.takeFinished();
        QCOMPARE(finished.size(), size_t(1));
        QVERIFY(std::abs(finished[0].take.played[0].time - 1) < 1e-6);
        QCOMPARE(finished[0].take.played[0].speed, 0.5);
        QVERIFY(std::abs(finished[0].take.played[1].time - 1.6) < 1e-6);
        QCOMPARE(finished[0].take.played[1].speed, 2.);
    }

    void pauseKeepsTheTake()
    {
        prepare(4);
        playAt({{1, 60}}, 1.2);
        change([](PlaybackSettings &s) { s.isPlaying = false; });
        playAt({{1, 72}}, 5); // not for the song
        release(60);
        change([](PlaybackSettings &s) { s.isPlaying = true; });
        playAt({{0.3, 61}, {0.8, 62}, {1.3, 63}}, 3.5);
        const std::vector<RecordedTake> finished = recorder.takeFinished();
        QCOMPARE(finished.size(), size_t(1));
        QCOMPARE(pitches(finished[0].take), (std::vector<int>{60, 61, 62, 63}));
        QVERIFY(std::abs(finished[0].take.played[0].end - 1.2) < 1e-6);
        QVERIFY(std::abs(finished[0].take.played[1].time - 1.5) < 1e-6);
    }

    void jumpStartsATake()
    {
        prepare(20);
        playAt({{1, 60}, {1.5, 61}, {2, 62}, {2.5, 63}, {3, 64}}, 3.2);
        seek(6);
        std::vector<RecordedTake> finished = recorder.takeFinished();
        QCOMPARE(finished.size(), size_t(1));
        QCOMPARE(finished[0].reason, TakeEnd::Stopped);
        QVERIFY(finished[0].take.isInterrupted);
        QVERIFY(std::abs(finished[0].take.end - 3.2) < 1e-6);
        QCOMPARE(summarize(finished[0].take, *reviewTake(finished[0].take)).missed, 0);

        press(70); // at 6 s: nobody could know, so it is not expected
        playAt({{0.5, 71}, {1, 72}, {1.5, 73}, {2, 74}}, 2.2);
        recorder.stop(position());
        finished = recorder.takeFinished();
        QCOMPARE(finished.size(), size_t(1));
        const ReviewSummary summary = summarize(finished[0].take, *reviewTake(finished[0].take));
        QCOMPARE(summary.expected, 4);
        QCOMPARE(summary.correct, 4);
        QCOMPARE(summary.extra, 0);
    }

    void shortTakesAreForgotten()
    {
        prepare(20);
        playAt({{1, 60}, {1.5, 61}}, 2);
        seek(6);
        wait(1);
        seek(0);
        QVERIFY(recorder.takeFinished().empty());
    }

    void stoppedAfterTheLastNote() // but before the song restarts
    {
        prepare(2);
        playAt({{1, 60}, {1.5, 61}}, 2.2);
        recorder.stop(position());
        const std::vector<RecordedTake> finished = recorder.takeFinished();
        QCOMPARE(finished.size(), size_t(1));
        QCOMPARE(finished[0].reason, TakeEnd::SongEnd);
        QVERIFY(!finished[0].take.isInterrupted);
    }

    void longPauseBeforeTheRestart() // the review does not wait for it
    {
        prepare(2, [](PlaybackSettings &s) { s.pause = 40; });
        playAt({{1, 60}, {1.5, 61}}, 2.8);
        QVERIFY(recorder.takeFinished().empty());
        wait(0.2);
        QCOMPARE(recorder.takeFinished().size(), size_t(1));
        playAt({{1, 50}}, 38); // after the song, then before its beginning
        QVERIFY(recorder.takeFinished().empty());
        playAt({{1.9, 60}}, 25);
        const std::vector<RecordedTake> finished = recorder.takeFinished();
        QCOMPARE(finished.size(), size_t(1));
        QCOMPARE(pitches(finished[0].take), (std::vector<int>{60}));
    }

    // Without any pause, the last note of a turn can be played during the next one, and the first one before
    void loopWithoutPause()
    {
        prepare(10, [](PlaybackSettings &s) { s.isLoopOn = true; s.loopBegin = 2; s.loopEnd = 3.1; s.pause = 0; }); // 62 at 2 s, 63, 64 at 3 s
        seek(2);
        playAt({{0.02, 62}, {0.5, 63}, {1.14, 64}, {1.16, 62}, {1.6, 63}, {2.1, 64}, {2.17, 62}, {2.7, 63}, {3.2, 64}}, 5);
        const std::vector<RecordedTake> finished = recorder.takeFinished();
        QCOMPARE(finished.size(), size_t(3)); // nothing was played in the next ones
        for (const RecordedTake &recorded : finished)
        {
            QCOMPARE(recorded.reason, TakeEnd::LoopEnd);
            QCOMPARE(recorded.take.played.size(), size_t(3));
            const ReviewSummary summary = summarize(recorded.take, *reviewTake(recorded.take));
            QCOMPARE(summary.expected, 3);
            QCOMPARE(summary.correct, 3);
            QCOMPARE(summary.extra, 0);
        }
    }

    void trackAndTransposition()
    {
        prepare(3, [](PlaybackSettings &s) { s.track = 1; s.transpose = 2; });
        playAt({{1, 62}, {1.5, 63}, {2, 64}}, 4);
        const std::vector<RecordedTake> finished = recorder.takeFinished();
        QCOMPARE(finished.size(), size_t(1));
        QCOMPARE(finished[0].take.track, 0);
        QCOMPARE(finished[0].take.transpose, 2);
        QCOMPARE(summarize(finished[0].take, *reviewTake(finished[0].take)).correct, 3);
    }

    void onlyWhatThePlayerDoes()
    {
        prepare(3);
        wait(1);
        NoteEvent event;
        event.message = {{0x90, 60, 80}, 3};
        event.time = time;
        event.songTime = 1;
        event.speed = 1;
        event.jump = jump;
        NoteEvent echo = event, old = event, rhythm = event, pedal = event, otherChannel = event, later = event;
        echo.isEcho = true;
        old.jump--;
        rhythm.message.data[0] = 0x99;
        pedal.message = {{0xb0, 64, 127}, 3};
        otherChannel.message.data[0] = 0x91;
        later.time += 100 * ms;
        later.message.data[0] = 0x91;
        for (const NoteEvent &each : {echo, old, rhythm, pedal, event, otherChannel, later}) recorder.add(each);
        recorder.stop(10);
        const std::vector<RecordedTake> finished = recorder.takeFinished();
        QCOMPARE(finished.size(), size_t(1));
        QCOMPARE(finished[0].take.played.size(), size_t(2)); // "event" and "later"
    }
};

QTEST_APPLESS_MAIN(TestRecorder)
#include "tst_recorder.moc"
