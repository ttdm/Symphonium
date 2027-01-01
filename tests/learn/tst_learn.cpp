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
        m.songTime = 0;
        play(m, 3);
        QVERIFY(m.songTime < 1.001); // waiting for the player
        for (const auto &c : notesOn(m.midiout->sent)) QCOMPARE(c.second, 1);
        press(m, 60);
        play(m, 0.8);
        const auto count = notesOn(m.midiout->sent);
        QCOMPARE(count.size(), size_t(11));
        for (const auto &c : count) QCOMPARE(c.second, 1);
    }

    void notesTransposedOutOfRangeAreNotExpected()
    {
        GameManager m;
        load(m, song({{0, 0.5, 1, 120}, {0, 2, 3, 60}}));
        m.gameMode = 1;
        m.transpose = 50;
        m.songTime = 0;
        play(m, 1);
        QVERIFY(m.songTime > 0.9);
    }
};

QTEST_MAIN(TestLearn)
#include "tst_learn.moc"
