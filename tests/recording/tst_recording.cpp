// The Play mode of the application: what is played is recorded, then compared with the song
#include "testsupport.h"

class TestRecording : public QObject
{
    Q_OBJECT

    std::unique_ptr<Sandbox> sandbox;
    std::unique_ptr<GameManager> m;
    int reviews = 0;

    // Note 60 at 1 s, 61 at 1.5 s... on the first track, the same ones an octave lower on the second
    QString song(const QString &name = "a.mid", int count = 8) const
    {
        QList<Note> notes;
        for (int i = 0; i < count; i++) notes << Note{0, 1 + i * 0.5, 1.4 + i * 0.5, 60 + i} << Note{1, 1 + i * 0.5, 1.4 + i * 0.5, 48 + i};
        return writeMidi(sandbox->path(name), notes, 2);
    }
    // Play the song from "from", "late" seconds too late
    void playAll(int from, int to, double late, int shift = 0)
    {
        for (int i = from; i < to; i++)
        {
            play(*m, std::max(0., 1 + i * 0.5 + late - m->songTime));
            press(*m, 60 + i + shift);
            release(*m, 60 + i + shift);
        }
    }
    void startPlayMode(const QString &path)
    {
        load(*m, path);
        m->gameMode = 2;
        m->selectedTrack = 1;
    }

private slots:
    void init()
    {
        sandbox.reset(new Sandbox);
        m.reset(new GameManager);
        reviews = 0;
        m->takeReviewed = [this]() { reviews++; };
    }
    void cleanup()
    {
        m.reset();
        sandbox.reset();
    }

    void endOfTheSong()
    {
        startPlayMode(song());
        playAll(0, 8, 0.1);
        play(*m, 1.5);
        m->waitForReviews();
        QCOMPARE(reviews, 1);
        QVERIFY(m->reviewed);
        QCOMPARE(m->reviewed->reason, TakeEnd::SongEnd);
        QCOMPARE(m->reviewed->take.track, 0);
        QCOMPARE(m->reviewed->summary.expected, 8);
        QCOMPARE(m->reviewed->summary.correct, 8);
        QVERIFY(std::abs(m->reviewed->summary.offset - 0.1) < 0.005);
        QVERIFY(!m->review); // not in Play mode
    }

    void stop()
    {
        startPlayMode(song());
        playAll(0, 6, 0);
        m->isMIDIPlaying = false;
        m->silence();
        m->waitForReviews();
        QCOMPARE(reviews, 0); // only a pause
        m->seek(0);
        m->waitForReviews();
        QCOMPARE(reviews, 1);
        QCOMPARE(m->reviewed->reason, TakeEnd::Stopped);
        QCOMPARE(m->reviewed->summary.correct, 6);
        QCOMPARE(m->reviewed->summary.missed, 0);
    }

    void otherSettingsStartATake_data()
    {
        QTest::addColumn<int>("change");
        QTest::addColumn<int>("reviews");
        QTest::newRow("track") << 0 << 1;
        QTest::newRow("transposition") << 1 << 1;
        QTest::newRow("loop") << 2 << 1;
        QTest::newRow("mode") << 3 << 1;
        QTest::newRow("speed") << 4 << 0;
        QTest::newRow("volume") << 5 << 0;
        QTest::newRow("bounds of a loop that is off") << 6 << 0;
    }
    void otherSettingsStartATake()
    {
        QFETCH(int, change);
        startPlayMode(song());
        playAll(0, 5, 0);
        if (change == 0) m->selectedTrack = 2;
        if (change == 1) m->transpose = 1;
        if (change == 2) { m->isIntervalOn = true; m->intFinalTime = 5; }
        if (change == 3) m->gameMode = 0;
        if (change == 4) m->RTFactor = 0.5;
        if (change == 5) m->userVolumeMultiplier = 0.5;
        if (change == 6) m->intFinalTime = 5;
        play(*m, 0.1);
        m->waitForReviews();
        QTEST(reviews, "reviews");
    }

    void onlyInPlayMode()
    {
        startPlayMode(song());
        for (int mode : {0, 1})
        {
            m->gameMode = mode;
            m->seek(0);
            playAll(0, 8, 0);
            m->seek(0);
        }
        m->waitForReviews();
        QCOMPARE(reviews, 0);
    }

    void loopTurns()
    {
        startPlayMode(song());
        m->isIntervalOn = true;
        m->intInitTime = 1;
        m->intFinalTime = 2; // the notes 60, 61 and 62
        m->options.timeB4Restart = 1;
        m->seek(0.5);
        for (int turn = 0; turn < 3; turn++)
        {
            playAll(0, 3, 0.05);
            play(*m, 0.6);
        }
        m->waitForReviews();
        QCOMPARE(reviews, 2); // and the third one soon
        QCOMPARE(m->reviewed->reason, TakeEnd::LoopEnd);
        QCOMPARE(m->reviewed->summary.correct, 3);
        QCOMPARE(m->reviewed->summary.expected, 3);
    }

    void otherSong() // the review of the previous one must not be shown
    {
        startPlayMode(song());
        playAll(0, 6, 0);
        m->selectMIDIFile(song("b.mid"));
        m->waitForReviews();
        QCOMPARE(reviews, 0);
        QVERIFY(!m->reviewed);
        m->seek(0);
        playAll(0, 6, 0);
        m->seek(0);
        m->waitForReviews();
        QCOMPARE(reviews, 1);
        QCOMPARE(m->reviewed->take.notes, m->songNotes);
    }

    void closedWhilePlaying()
    {
        startPlayMode(song());
        playAll(0, 6, 0);
        m.reset(); // must neither crash nor call takeReviewed()
        QCOMPARE(reviews, 0);
    }

    void reviewMode()
    {
        startPlayMode(song());
        m->transpose = 2;
        m->seek(0);
        playAll(0, 8, 0.1, 2);
        m->startReview(); // ends the take
        QVERIFY(!m->isMIDIPlaying);
        QVERIFY(!m->review);
        m->waitForReviews();
        QVERIFY(m->review);
        QCOMPARE(m->review, m->reviewed->review);

        m->isOffsetRemoved = true;
        m->showReview();
        QVERIFY(std::abs(m->review->results[0].timing) < 0.005);
        QVERIFY(std::abs(m->review->played[0].time - 1) < 0.005);
        m->isOffsetRemoved = false;
        m->showReview();
        QCOMPARE(m->review, m->reviewed->review);

        // The settings of the take are shown and heard, even if they were changed since
        m->transpose = 0;
        m->selectedTrack = 0;
        QCOMPARE(m->shownTranspose(), 2);
        QCOMPARE(m->shownTrack(), 1);
        RtMidiOut::clearSent();
        m->isMIDIPlaying = true;
        m->seek(0.9);
        play(*m, 0.3);
        QCOMPARE(notesOn(RtMidiOut::sent()), (std::map<int, int>{{62, 1}, {50, 1}}));
        QVERIFY(m->reviewed->take.played.size() == 8);

        m->gameMode = 0;
        m->update();
        QVERIFY(!m->review);
        QCOMPARE(m->shownTranspose(), 0);
    }

    void withTheThread()
    {
        m->startEngine();
        startPlayMode(song("short.mid", 1));
        m->options.timeB4Restart = 0;
        m->seek(0.7);
        QElapsedTimer timer;
        timer.start();
        bool isPressed = false;
        while (reviews == 0 && timer.elapsed() < 5000)
        {
            m->update();
            if (!isPressed && m->songTime > 1 && m->songTime < 1.3)
            {
                isPressed = true;
                press(*m, 60);
            }
            QTest::qWait(2);
        }
        QCOMPARE(reviews, 1);
        QCOMPARE(m->reviewed->summary.correct, 1);
        QCOMPARE(m->reviewed->summary.expected, 1);
    }
};

QTEST_GUILESS_MAIN(TestRecording)
#include "tst_recording.moc"
