// Playing a song: timing, notes and messages sent to the MIDI output
#include "testsupport.h"

class TestPlayback : public QObject
{
    Q_OBJECT

    QScopedPointer<Sandbox> sandbox;

    QString song(const QList<Note> &notes, int tracks = 1, std::function<void(smf::MidiFile &)> extra = {})
    {
        return writeMidi(sandbox->path("song.mid"), notes, tracks, extra);
    }

    // A melody on channels 1 and 4, percussion on channel 10
    QString band()
    {
        return song({}, 3, [](smf::MidiFile &f) {
            f.addNoteOn(0, 1000, 0, 60, 80);
            f.addNoteOff(0, 3000, 0, 60);
            f.addNoteOn(1, 1000, 3, 64, 80);
            f.addNoteOff(1, 3000, 3, 64);
            f.addNoteOn(2, 1000, 9, 60, 80); // same number as the first note
            f.addNoteOff(2, 1500, 9, 60);
        });
    }
    static std::set<int> channelsOfNotes(const std::vector<MidiMsg> &sent)
    {
        std::set<int> channels;
        for (const MidiMsg &msg : sent) if (isNoteOn(msg)) channels.insert(msg[0] & 0x0f);
        return channels;
    }

    // Instruments 40 then 41 on the fourth channel, given by the first track; bank 8 before the second one
    QString instruments()
    {
        return song({}, 3, [](smf::MidiFile &f) {
            f.addPatchChange(0, 100, 3, 40);
            f.addController(0, 2000, 3, 0, 8);
            f.addPatchChange(0, 2000, 3, 41);
            f.addController(1, 2000, 3, 7, 100);
            f.addNoteOn(1, 3000, 3, 64, 80);
            f.addNoteOff(1, 4000, 3, 64);
            f.addPatchChange(2, 100, 0, 5); // the instrument of the player, in learn and play modes
            f.addNoteOn(2, 3500, 0, 60, 80);
            f.addNoteOff(2, 4000, 0, 60);
        });
    }
    static std::vector<MidiMsg> instrumentChanges(const std::vector<MidiMsg> &sent, int channel)
    {
        std::vector<MidiMsg> changes;
        for (const MidiMsg &msg : sent)
            if (msg[0] == 0xc0 + channel || (msg[0] == 0xb0 + channel && (msg[1] == 0 || msg[1] == 32))) changes.push_back(msg);
        return changes;
    }

    static std::map<int, int> volumes(const std::vector<MidiMsg> &sent) // last one of each channel
    {
        std::map<int, int> last;
        for (const MidiMsg &msg : sent) if ((msg[0] & 0xf0) == 0xb0 && msg[1] == 7) last[msg[0] & 0x0f] = msg[2];
        return last;
    }

private slots:
    void init() { sandbox.reset(new Sandbox); }
    void cleanup() { sandbox.reset(); }

    void songIsPlayedAtTheRightSpeed()
    {
        GameManager m;
        load(m, song({{0, 59, 60, 60}}));
        m.seek(0);
        QElapsedTimer clock;
        clock.start();
        m.qtime.restart();
        while (clock.elapsed() < 1000) { QThread::usleep(1500); m.update(); }
        const double real = clock.nsecsElapsed() / 1e9;
        QVERIFY2(std::abs(m.songTime - real) < 0.02, qPrintable(QString("%1 s played in %2 s").arg(m.songTime).arg(real)));
    }

    void firstNoteIsPlayedWithoutDelayBeforeRestarting()
    {
        GameManager m;
        m.options.timeB4Restart = 0;
        load(m, song({{0, 0, 0.5, 60}, {0, 0.5, 1, 62}}));
        play(m, 1.3);
        auto count = notesOn(RtMidiOut::sent());
        QVERIFY(count[60] >= 1);
        QCOMPARE(count[62], 1);
        play(m, 1); // the song loops
        QCOMPARE(notesOn(RtMidiOut::sent())[60], 3); // at 0 s, about 1 s and about 2 s
    }

    void everyNoteOfTheLibraryIsPlayedOnce()
    {
        int files = 0;
        QDirIterator it(QFINDTESTDATA("../../MIDIlibrary"), {"*.mid"}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext())
        {
            const QString path = it.next();
            GameManager m;
            load(m, path);
            QVERIFY2(m.isMidiSelectedFileValid, qPrintable(path));
            size_t expected = 0, sent = 0;
            for (int t = 0; t < m.midifile.getTrackCount(); t++)
                for (int e = 0; e < m.midifile[t].getEventCount(); e++) if (m.midifile[t][e].isNoteOn()) expected++;
            while (m.songTime < m.songDuration + 0.1) m.advance(0.05);
            for (const MidiMsg &msg : RtMidiOut::sent()) if (isNoteOn(msg)) sent++;
            QVERIFY2(sent == expected && sounding(RtMidiOut::sent()).empty(), qPrintable(QString("%1: %2 notes, %3 sent").arg(path).arg(expected).arg(sent)));
            files++;
        }
        QVERIFY(files > 0);
    }

    void onlyTheIntervalIsPlayed_data()
    {
        QTest::addColumn<int>("mode");
        QTest::newRow("listen") << 0;
        QTest::newRow("learn") << 1;
        QTest::newRow("play") << 2;
    }
    void onlyTheIntervalIsPlayed()
    {
        QFETCH(int, mode);
        GameManager m;
        QList<Note> notes;
        for (int i = 0; i < 40; i++) notes << Note{1, i * 0.5 + 0.1, i * 0.5 + 0.3, 30 + i};
        notes << Note{0, 3.2, 3.4, 90}; // in learn mode: outside the interval, must not be waited for
        load(m, song(notes, 2));
        m.gameMode = mode;
        m.selectedTrack = mode == 0 ? 0 : 1;
        m.isIntervalOn = true;
        m.intInitTime = 5;
        m.intFinalTime = 10;
        m.seek(2.5);
        play(m, 9); // 2.5 s before, 5 s, and not yet the next loop
        const auto count = notesOn(RtMidiOut::sent());
        for (int i = 0; i < 40; i++)
        {
            const double t = i * 0.5 + 0.1;
            const int expected = t >= 5 && t <= 10 ? 1 : 0;
            QVERIFY2((count.count(30 + i) ? count.at(30 + i) : 0) == expected, qPrintable(QString("note at %1 s").arg(t)));
        }
    }

    void noNoteIsStuckAfterALoop()
    {
        GameManager m;
        load(m, song({{0, 2, 19, 60}, {0, 19, 20, 62}}));
        m.options.timeB4Restart = 1;
        m.isIntervalOn = true;
        m.intInitTime = 1;
        m.intFinalTime = 3;
        m.seek(0.5);
        while (m.songTime < 3.4) play(m, 0.004);
        play(m, 0.3);
        QVERIFY(m.songTime < 1.5); // looped
        QVERIFY(sounding(RtMidiOut::sent()).empty());
    }

    void stopSilencesEveryChannel()
    {
        GameManager m;
        m.createRTMIDIobjects();
        m.sendStopMessage();
        std::set<int> channels;
        for (const MidiMsg &msg : RtMidiOut::sent()) if ((msg[0] & 0xf0) == 0xb0 && msg[1] == 123) channels.insert(msg[0] & 0x0f);
        QCOMPARE(channels.size(), size_t(16));
    }

    void volumeIsStoredByChannel()
    {
        GameManager m;
        load(m, song({{0, 1, 2, 60}}, 24, [](smf::MidiFile &f) {
            for (int t = 0; t < 24; t++) f.addController(t, 500, 3, 7, 100 + t % 4);
        }));
        m.transpose = 0;
        m.restreamMIDIIn = false;
        m.isIntervalOn = false;
        play(m, 4);
        QCOMPARE(m.transpose, 0);
        QCOMPARE(m.restreamMIDIIn, false);
        QCOMPARE(m.isIntervalOn, false);
        const std::map<int, int> expected = {{3, 103}}; // the others are not sent again
        QCOMPARE(volumes(RtMidiOut::sent()), expected);
    }

    void notesTransposedOutOfRangeAreNotSent()
    {
        GameManager m;
        load(m, song({{0, 0.1, 0.5, 120}, {0, 0.1, 0.5, 5}, {0, 0.1, 0.5, 60}}));
        for (int transpose : {50, -50})
        {
            m.transpose = transpose;
            m.seek(0);
            play(m, 0.6);
        }
        for (const MidiMsg &msg : RtMidiOut::sent()) for (size_t i = 1; i < msg.size(); i++) QVERIFY(msg[i] < 128);
        const auto count = notesOn(RtMidiOut::sent());
        QVERIFY(count.count(110) && count.count(10) && count.count(70) && count.count(55));
        QCOMPARE(count.size(), size_t(4));
    }

    void percussionStaysOnItsChannel()
    {
        GameManager m;
        load(m, band());
        m.seek(0);
        play(m, 1.2);
        QCOMPARE(channelsOfNotes(RtMidiOut::sent()), std::set<int>({0, 9}));
        play(m, 1); // the end of the percussion does not stop the note of the melody
        QCOMPARE(sounding(RtMidiOut::sent()), std::set<int>({60, 64}));
        play(m, 1);
        QVERIFY(sounding(RtMidiOut::sent()).empty());
    }

    void percussionIsSilencedOnItsChannel()
    {
        GameManager m;
        load(m, band());
        m.seek(0);
        play(m, 1.2);
        QCOMPARE(sounding(RtMidiOut::sent()).size(), size_t(3));
        m.silence();
        QVERIFY(sounding(RtMidiOut::sent()).empty());
    }

    void percussionIsNotTransposed()
    {
        GameManager m;
        load(m, band());
        m.transpose = 5;
        m.seek(0);
        play(m, 1.2);
        QCOMPARE(sounding(RtMidiOut::sent()), std::set<int>({65, 69, 9 * 128 + 60}));
    }

    void instrumentsAreSeparatedOnDemand()
    {
        GameManager m;
        load(m, band());
        m.options.separateChannelsChoice = true;
        m.seek(0);
        play(m, 1.2);
        QCOMPARE(sounding(RtMidiOut::sent()), std::set<int>({60, 3 * 128 + 64, 9 * 128 + 60}));
        m.silence();
        QVERIFY(sounding(RtMidiOut::sent()).empty());
    }

    void instrumentsAreRestoredAfterAJump()
    {
        GameManager m;
        load(m, instruments());
        m.options.separateChannelsChoice = true;
        m.silence(); // called by every jump
        m.seek(2.5);
        play(m, 0.1);
        const std::vector<MidiMsg> second = {{0xb3, 0, 8}, {0xc3, 41}};
        QCOMPARE(instrumentChanges(RtMidiOut::sent(), 3), second);
        QCOMPARE(volumes(RtMidiOut::sent())[3], 100);

        RtMidiOut::clearSent();
        m.silence(); // a pause: the device already knows the instruments
        play(m, 0.1);
        QVERIFY(instrumentChanges(RtMidiOut::sent(), 3).empty());

        m.silence();
        m.seek(1);
        play(m, 0.1);
        const std::vector<MidiMsg> first = {{0xb3, 0, 0}, {0xc3, 40}};
        QCOMPARE(instrumentChanges(RtMidiOut::sent(), 3), first);
    }

    void instrumentsOfThePreviousSongAreForgotten()
    {
        GameManager m;
        load(m, instruments());
        m.seek(0);
        play(m, 1);
        RtMidiOut::clearSent();
        m.selectMIDIFile(song({{0, 1, 2, 60}}));
        const std::vector<MidiMsg> piano = {{0xc3, 0}};
        QCOMPARE(instrumentChanges(RtMidiOut::sent(), 3), piano);
    }

    void accompanimentHasItsInstruments_data()
    {
        QTest::addColumn<int>("mode");
        QTest::addColumn<bool>("separate");
        QTest::newRow("learn") << 1 << true;
        QTest::newRow("play") << 2 << true;
        QTest::newRow("learn, one channel") << 1 << false;
        QTest::newRow("play, one channel") << 2 << false;
    }
    void accompanimentHasItsInstruments()
    {
        QFETCH(int, mode);
        QFETCH(bool, separate);
        GameManager m;
        load(m, instruments());
        m.options.separateChannelsChoice = separate;
        m.gameMode = mode;
        m.selectedTrack = 3;
        m.seek(1);
        play(m, 2.2);
        const std::vector<MidiMsg> expected = {{0xc3, 40}, {0xb3, 0, 8}, {0xc3, 41}};
        QCOMPARE(instrumentChanges(RtMidiOut::sent(), 3), separate ? expected : std::vector<MidiMsg>());
        QVERIFY(instrumentChanges(RtMidiOut::sent(), 0).empty()); // the one of the player does not change
        QCOMPARE(channelsOfNotes(RtMidiOut::sent()), std::set<int>({separate ? 3 : 0}));
    }

    void sysexIsSentEntirely()
    {
        const std::vector<unsigned char> gmReset = {0xF0, 0x7E, 0x7F, 0x09, 0x01, 0xF7};
        GameManager m;
        load(m, song({{0, 1, 2, 60}}, 1, [&](smf::MidiFile &f) {
            std::vector<unsigned char> data = gmReset;
            f.addEvent(0, 500, data);
        }));
        play(m, 4);
        int complete = 0;
        for (const MidiMsg &msg : RtMidiOut::sent()) if (msg[0] == 0xF0) { QVERIFY(msg == gmReset); complete++; }
        QCOMPARE(complete, 1);
    }
};

QTEST_MAIN(TestPlayback)
#include "tst_playback.moc"
