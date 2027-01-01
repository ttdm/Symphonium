// Information read from the MIDI file: names of the tracks, measures
#include "testsupport.h"

using Signatures = std::vector<std::array<int, 3>>; // tick, beats, value

class TestSongInfo : public QObject
{
    Q_OBJECT

    QScopedPointer<Sandbox> sandbox;

    // One note at the start of each quarter, 1 s long
    static QList<Note> quarters(int count)
    {
        QList<Note> notes;
        for (int i = 0; i < count; i++) notes << Note{0, double(i), i + 0.5, 60};
        return notes;
    }
    void open(GameManager &m, const QList<Note> &notes, std::function<void(smf::MidiFile &)> extra)
    {
        load(m, writeMidi(sandbox->path("song.mid"), notes, 4, extra));
    }
    static QList<double> times(const GameManager &m)
    {
        QList<double> result;
        for (const Measure &measure : m.measures) result << measure.time;
        return result;
    }
    static QList<int> numbers(const GameManager &m)
    {
        QList<int> result;
        for (const Measure &measure : m.measures) result << measure.number;
        return result;
    }

private slots:
    void init() { sandbox.reset(new Sandbox); }
    void cleanup() { sandbox.reset(); }

    // ---- Track names ----

    void trackNames()
    {
        GameManager m;
        open(m, quarters(4), [](smf::MidiFile &f) {
            f.addTrackName(0, 0, "Piano right");
            f.addTrackName(1, 0, "  ");
            f.addTrackName(2, 0, "Fr\xC3\xB6hlich"); // UTF-8
            f.addTrackName(3, 0, "Fr\xF6hlich");     // Latin-1
        });
        QCOMPARE(m.trackName(0), QString("Piano right"));
        QCOMPARE(m.trackName(1), QString());
        QCOMPARE(m.trackName(2), QString::fromUtf8("Fröhlich"));
        QCOMPARE(m.trackName(3), QString::fromUtf8("Fröhlich"));
    }

    void tracksWithoutNotes()
    {
        GameManager m;
        open(m, {{1, 0, 1, 60}}, [](smf::MidiFile &f) { f.addTrackName(0, 0, "Title"); });
        QVERIFY(!m.trackHasNotes(0));
        QVERIFY(m.trackHasNotes(1));
    }

    // ---- Measures ----

    void measuresFollowTheTimeSignature()
    {
        GameManager m;
        open(m, quarters(10), [](smf::MidiFile &f) { f.addTimeSignature(0, 0, 3, 4); });
        QCOMPARE(times(m), QList<double>({0, 3, 6, 9}));
        QCOMPARE(numbers(m), QList<int>({1, 2, 3, 4}));
    }

    void measuresFollowTheTempo()
    {
        GameManager m;
        open(m, quarters(8), [](smf::MidiFile &f) {
            f.addTimeSignature(0, 0, 2, 4);
            f.addTempo(0, 2000, 30); // twice slower from the second measure
            f.addTempo(0, 4000, 120); // then twice faster
        });
        QCOMPARE(times(m), QList<double>({0, 2, 6, 7}));
    }

    void measuresFollowSignatureChanges()
    {
        GameManager m;
        open(m, quarters(12), [](smf::MidiFile &f) { f.addTimeSignature(0, 0, 2, 4); f.addTimeSignature(0, 4000, 4, 4); });
        QCOMPARE(times(m), QList<double>({0, 2, 4, 8}));
        QCOMPARE(numbers(m), QList<int>({1, 2, 3, 4}));
    }

    void pickupMeasureIsNumberedZero()
    {
        GameManager m;
        open(m, quarters(9), [](smf::MidiFile &f) { f.addTimeSignature(0, 0, 1, 4); f.addTimeSignature(0, 1000, 4, 4); });
        QCOMPARE(times(m), QList<double>({0, 1, 5}));
        QCOMPARE(numbers(m), QList<int>({0, 1, 2}));
    }

    // for the metronome: "!" for the first ones
    void beats_data()
    {
        QTest::addColumn<Signatures>("signatures");
        QTest::addColumn<QString>("expected");
        QTest::newRow("3/4") << Signatures{{0, 3, 4}} << "0! 1 2 3! 4 5";
        QTest::newRow("2/2") << Signatures{{0, 2, 2}} << "0! 2 4!";
        QTest::newRow("6/8") << Signatures{{0, 6, 8}} << "0! 1.5 3! 4.5";
        QTest::newRow("9/8") << Signatures{{0, 9, 8}} << "0! 1.5 3 4.5!";
        QTest::newRow("3/8") << Signatures{{0, 3, 8}} << "0! 0.5 1 1.5! 2 2.5 3! 3.5 4 4.5! 5 5.5";
        QTest::newRow("pickup") << Signatures{{0, 1, 4}, {1000, 4, 4}} << "0 1! 2 3 4 5!";
        QTest::newRow("change") << Signatures{{0, 2, 4}, {4000, 3, 4}} << "0! 1 2! 3 4! 5";
    }
    void beats()
    {
        QFETCH(Signatures, signatures);
        QFETCH(QString, expected);
        GameManager m;
        QList<Note> notes; // on every eighth, for the 3/8
        for (int i = 0; i < 12; i++) notes << Note{0, i / 2., i / 2. + 0.2, 60};
        open(m, notes, [&](smf::MidiFile &f) { for (const auto &[tick, beats, value] : signatures) f.addTimeSignature(0, tick, beats, value); });
        QStringList found;
        for (const PlayableSong::Beat &beat : m.beats) found << QString::number(beat.seconds) + (beat.isFirst ? "!" : "");
        QCOMPARE(found.join(' '), expected);
    }

    void noMeasuresWithoutTimeSignature()
    {
        GameManager m;
        open(m, quarters(16), {});
        QVERIFY(m.measures.empty());
        QVERIFY(m.beats.empty());
    }

    void noMeasuresWhenTheNotesDoNotFollowThem()
    {
        GameManager m;
        QList<Note> notes; // recorded without a metronome: the signature is only the default of the software
        for (int i = 0; i < 60; i++) notes << Note{0, i * 0.77 + 0.3, i * 0.77 + 0.6, 60};
        open(m, notes, [](smf::MidiFile &f) { f.addTimeSignature(0, 0, 4, 4); });
        QVERIFY(m.measures.empty());
    }

    void measuresOfThePreviousSongAreForgotten()
    {
        GameManager m;
        open(m, quarters(8), [](smf::MidiFile &f) { f.addTimeSignature(0, 0, 4, 4); });
        QVERIFY(!m.measures.empty());
        open(m, quarters(8), {});
        QVERIFY(m.measures.empty());
    }

    void measuresAreFoundInTheLibrary()
    {
        int files = 0, withMeasures = 0;
        QDirIterator it(QFINDTESTDATA("../../MIDIlibrary"), {"*.mid"}, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext())
        {
            GameManager m;
            load(m, it.next());
            files++;
            if (!m.measures.empty()) withMeasures++;
        }
        QCOMPARE(files - withMeasures, 4); // the only ones without a time signature
    }
};

QTEST_MAIN(TestSongInfo)
#include "tst_songinfo.moc"
