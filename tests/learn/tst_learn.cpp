// Learn mode: the song waits for the player
#include "testsupport.h"

class TestLearn : public QObject
{
    Q_OBJECT

    QScopedPointer<Sandbox> sandbox;

    QString song(const QList<Note> &notes, int tracks = 1, std::function<void(smf::MidiFile &)> extra = {})
    {
        return writeMidi(sandbox->path("song.mid"), notes, tracks, extra);
    }
    void learn(GameManager &m, const QList<Note> &notes, int tracks = 1)
    {
        load(m, song(notes, tracks));
        m.gameMode = 1;
        m.seek(0);
    }

private slots:
    void init() { sandbox.reset(new Sandbox); }
    void cleanup() { sandbox.reset(); }

    void otherHandIsNotRepeatedWhileWaiting()
    {
        GameManager m;
        QList<Note> notes = {{0, 1, 2, 60}, {1, 1.5, 2, 39}};
        for (int i = 0; i < 10; i++) notes << Note{1, 0.99 + i * 0.001, 2, 40 + i}; // some are played just before waiting
        load(m, song(notes, 2));
        m.gameMode = 1;
        m.selectedTrack = 1;
        m.seek(0);
        play(m, 3);
        QVERIFY(m.songTime < 1.001); // waiting for the player
        for (const auto &c : notesOn(RtMidiOut::sent())) QCOMPARE(c.second, 1);
        press(m, 60);
        play(m, 0.8);
        const auto count = notesOn(RtMidiOut::sent());
        QCOMPARE(count.size(), size_t(11));
        for (const auto &c : count) QCOMPARE(c.second, 1);
    }

    void notesTransposedOutOfRangeAreNotExpected()
    {
        GameManager m;
        load(m, song({{0, 0.5, 1, 120}, {0, 2, 3, 60}}));
        m.gameMode = 1;
        m.transpose = 50;
        m.seek(0);
        play(m, 1);
        QVERIFY(m.songTime > 0.9);
    }

    void percussionIsExpectedOnlyIfItsTrackIsChosen()
    {
        const QString path = song({{0, 2, 3, 60}}, 2, [](smf::MidiFile &file) {
            file.addNoteOn(1, 1000, 9, 36, 80);
            file.addNoteOff(1, 1100, 9, 36, 0);
        });
        for (int track : {0, 2})
        {
            GameManager m;
            load(m, path);
            m.gameMode = 1;
            m.selectedTrack = track;
            m.seek(0);
            play(m, 3);
            const double expected = track == 0 ? 2 : 1; // waits for the piano note, or for the drum
            QVERIFY2(std::abs(m.songTime - expected) < 0.01, qPrintable(QString::number(m.songTime)));
        }
    }

    void repeatedNoteNeedsANewPress()
    {
        GameManager m;
        learn(m, {{0, 1, 1.5, 60}, {0, 2, 2.5, 60}});
        play(m, 1.5);
        QVERIFY(m.songTime < 1.01);
        press(m, 60);
        play(m, 2);
        QVERIFY(m.songTime > 1.9 && m.songTime < 2.01); // the key is still held: not enough
        release(m, 60);
        play(m, 1);
        QVERIFY(m.songTime < 2.01);
        press(m, 60);
        play(m, 0.5);
        QVERIFY(m.songTime > 2.4);
    }

    void keySentOnTwoChannelsIsOnePress()
    {
        GameManager m;
        learn(m, {{0, 1, 1.5, 60}, {0, 1.2, 1.4, 60}});
        play(m, 0.9);
        for (const MidiMsg &message : {MidiMsg{0x90, 60, 80}, MidiMsg{0x91, 60, 80}}) m.midiin->receive(message); // a keyboard that plays two sounds at once
        m.readMIDIin();
        play(m, 1);
        QVERIFY(m.songTime > 1.1 && m.songTime < 1.21); // the second note waits for another press
        QVERIFY(m.wrongNotes.empty());
    }

    void wrongNoteHeldDoesNotCountLater()
    {
        GameManager m;
        learn(m, {{0, 1, 1.5, 60}, {0, 3, 3.5, 62}});
        play(m, 0.9);
        press(m, 62); // wrong: 60 is expected
        press(m, 60);
        play(m, 4);
        QVERIFY(m.songTime > 2.9 && m.songTime < 3.01);
    }

    void heldKeyDoesNotCountAfterAJump()
    {
        GameManager m;
        learn(m, {{0, 1, 1.5, 60}});
        play(m, 0.9);
        press(m, 60);
        m.silence(); // called by every jump
        m.seek(0);
        play(m, 2);
        QVERIFY(m.songTime < 1.01);
    }

    void chordCanBeRolled()
    {
        GameManager m;
        learn(m, {{0, 1, 1.5, 60}, {0, 1, 1.5, 64}});
        play(m, 1.2);
        press(m, 60);
        play(m, 0.1);
        release(m, 60);
        press(m, 64);
        play(m, 0.5);
        QVERIFY(m.songTime > 1.4);
    }

    void chordNeedsAllItsNotes()
    {
        GameManager m;
        learn(m, {{0, 1, 1.5, 60}, {0, 1, 1.5, 64}});
        play(m, 1.2);
        press(m, 60);
        play(m, 1);
        release(m, 60);
        play(m, 1);
        press(m, 64); // much too late for a chord
        play(m, 1);
        QVERIFY(m.songTime < 1.01);
        press(m, 60);
        play(m, 0.5);
        QVERIFY(m.songTime > 1.4);
    }

    void notesCanBePlayedSlightlyEarly()
    {
        GameManager m;
        learn(m, {{0, 1, 1.05, 60}, {0, 1.1, 1.15, 60}, {0, 1.2, 1.25, 60}, {0, 9, 10, 72}});
        play(m, 0.9);
        for (int i = 0; i < 3; i++) // three quick repetitions, 0.1 s ahead
        {
            press(m, 60);
            play(m, 0.06);
            release(m, 60);
            play(m, 0.04);
        }
        play(m, 0.5);
        QVERIFY2(m.songTime > 1.6, qPrintable(QString::number(m.songTime)));
    }

    void unisonBetweenTracksNeedsOnePress()
    {
        GameManager m;
        learn(m, {{0, 1, 1.5, 60}, {1, 1.015, 1.5, 60}}, 2);
        play(m, 1.2);
        press(m, 60);
        play(m, 0.5);
        QVERIFY(m.songTime > 1.4);
    }

    void goodPlayerIsNeverBlocked_data()
    {
        QTest::addColumn<QString>("folder");
        for (const char *folder : {"0 Beginner", "1 Intermediate 1"}) QTest::newRow(folder) << folder;
    }
    void goodPlayerIsNeverBlocked()
    {
        QFETCH(QString, folder);
        int files = 0;
        QDirIterator it(QFINDTESTDATA("../../MIDIlibrary/" + folder), {"*.mid"}, QDir::Files);
        while (it.hasNext())
        {
            const QString path = it.next();
            GameManager m;
            load(m, path);
            m.gameMode = 1;
            //each note is pressed 0.05 s early; notes of the same pitch in unison are pressed once
            std::set<std::pair<double, int>> notes, presses; // time, pitch
            for (int t = 0; t < m.midifile.getTrackCount(); t++)
                for (int e = 0; e < m.midifile[t].getEventCount(); e++)
                    if (m.midifile[t][e].isNoteOn()) notes.insert({m.midifile[t][e].seconds, m.midifile[t][e].getP1()});
            std::map<int, double> last;
            for (const auto &note : notes)
            {
                if (last.count(note.second) && note.first - last[note.second] < 0.03) continue;
                last[note.second] = note.first;
                presses.insert({note.first - 0.05, note.second});
            }
            m.seek(-0.1);
            while (m.songTime < m.songDuration)
            {
                while (!presses.empty() && presses.begin()->first <= m.songTime)
                {
                    const int note = presses.begin()->second;
                    presses.erase(presses.begin());
                    release(m, note);
                    press(m, note);
                    QVERIFY2(m.wrongNotes.empty(), qPrintable(QString("%1: red at %2 s").arg(path).arg(m.songTime)));
                }
                const double before = m.songTime;
                m.advance(0.01);
                QVERIFY2(m.songTime > before, qPrintable(QString("%1: blocked at %2 s").arg(path).arg(before)));
            }
            files++;
        }
        QVERIFY(files > 0);
    }
};

QTEST_MAIN(TestLearn)
#include "tst_learn.moc"
