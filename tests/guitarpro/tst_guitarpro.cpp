// Guitar Pro files, versions 3 to 8: read as MIDI files, with the string and the fret of the notes
#include "testsupport.h"

#include <random>

#include "fingering.h"
#include "guitarpro.h"
#include "guitarproscore.h"
#include "instrument.h"

using GuitarPro::Bar;

class TestGuitarPro : public QObject
{
    Q_OBJECT

    static QByteArray content(const QString &name)
    {
        QFile file(QString(FILES "/") + name);
        if (!file.open(QIODevice::ReadOnly)) qFatal("%s not found", qPrintable(name));
        return file.readAll();
    }
    static SharedNotes notesOf(smf::MidiFile &midifile)
    {
        midifile.doTimeAnalysis();
        midifile.linkNotePairs();
        return readNotes(midifile);
    }
    static SharedNotes notesOf(const QString &name)
    {
        smf::MidiFile midifile;
        if (!GameManager::readMIDIFile(midifile, QString(FILES "/") + name)) qFatal("cannot read %s", qPrintable(name));
        return notesOf(midifile);
    }
    static QStringList versions(const QString &name) { return QDir(FILES).entryList({name + ".gp*"}); }
    static void allFiles()
    {
        QTest::addColumn<QString>("name");
        for (const QString &name : QDir(FILES).entryList({"*.gp*"})) QTest::newRow(qPrintable(name)) << name;
    }

    struct Played { int bar, string, fret; }; // one quarter note
    static GuitarPro::Score score(const std::vector<int> &tuning, const QList<Played> &notes, int bars = 1)
    {
        GuitarPro::Score score;
        score.bars.resize(bars);
        GuitarPro::Track track;
        track.tuning = tuning;
        track.program = 33;
        track.bars.resize(bars);
        for (const Played &note : notes)
        {
            GuitarPro::Beat beat;
            beat.start = track.bars[note.bar].size();
            beat.duration = 1;
            beat.notes.push_back({note.string, note.fret});
            track.bars[note.bar].push_back(beat);
        }
        score.tracks.push_back(track);
        return score;
    }
    static std::vector<int> tuning(const char *instrument)
    {
        std::vector<int> pitches;
        for (const Instrument::String &string : Instrument::find(instrument).strings) pitches.push_back(string.pitch);
        return pitches;
    }

private slots:
    void versionsGiveTheSameNotes_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<int>("number");
        QTest::newRow("notes") << "notes" << 28;
        QTest::newRow("strings") << "strings" << 6;
        QTest::newRow("tuplets") << "tuplets" << 8;
        QTest::newRow("repeats") << "repeat-close-multi" << 36;
    }
    void versionsGiveTheSameNotes()
    {
        QFETCH(QString, name);
        QFETCH(int, number);
        QVERIFY(versions(name).size() >= 3);
        const SharedNotes reference = notesOf(name + ".gpx");
        QCOMPARE(int(reference->size()), number);
        for (const QString &version : versions(name))
        {
            const SharedNotes notes = notesOf(version);
            QCOMPARE(notes->size(), reference->size());
            for (size_t i = 0; i < notes->size(); i++)
            {
                const SongNote &a = (*notes)[i], &b = (*reference)[i];
                QVERIFY2(a.pitch == b.pitch && a.string == b.string && a.fret == b.fret, qPrintable(version));
                QVERIFY2(std::abs(a.start - b.start) < 0.002 && std::abs(a.end - b.end) < 0.002, qPrintable(version));
            }
        }
    }

    void stringsAndFrets()
    {
        const SharedNotes notes = notesOf("strings.gp"); // one note on each string of a guitar: from fret 6 on the lowest to fret 1
        std::map<int, std::pair<int, int>> found;
        for (const SongNote &note : *notes) found[note.string] = {note.fret, note.pitch};
        const std::map<int, std::pair<int, int>> expected = {{0, {6, 46}}, {1, {5, 50}}, {2, {4, 54}}, {3, {3, 58}}, {4, {2, 61}}, {5, {1, 65}}};
        QVERIFY(found == expected);
    }

    void tuningsOfABass()
    {
        const GuitarPro::Score score = GuitarPro::readBinary(content("bass-tuning.gp5"));
        QCOMPARE(int(score.tracks.size()), 4);
        QVERIFY(score.tracks[1].tuning == tuning("bass6"));
        QVERIFY(score.tracks[2].tuning == tuning("bass4"));
        QCOMPARE(score.tracks[2].program, 33);
    }

    void repeats_data()
    {
        QTest::addColumn<QList<int>>("plays");
        QTest::addColumn<QList<int>>("starts");
        QTest::addColumn<QList<int>>("endings"); // bits
        QTest::addColumn<QList<int>>("expected");
        QTest::newRow("none") << QList<int>{0, 0} << QList<int>{} << QList<int>{0, 0} << QList<int>{0, 1};
        QTest::newRow("from the beginning") << QList<int>{0, 2, 0} << QList<int>{} << QList<int>{0, 0, 0} << QList<int>{0, 1, 0, 1, 2};
        QTest::newRow("four times") << QList<int>{0, 4, 0} << QList<int>{1} << QList<int>{0, 0, 0} << QList<int>{0, 1, 1, 1, 1, 2};
        QTest::newRow("two repeats") << QList<int>{2, 0, 2} << QList<int>{1} << QList<int>{0, 0, 0} << QList<int>{0, 0, 1, 2, 1, 2};
        QTest::newRow("no second start") << QList<int>{2, 0, 2} << QList<int>{} << QList<int>{0, 0, 0} << QList<int>{0, 0, 1, 2, 1, 2};
        QTest::newRow("two endings") << QList<int>{0, 2, 0, 0} << QList<int>{} << QList<int>{0, 1, 2, 0} << QList<int>{0, 1, 0, 2, 3};
        QTest::newRow("long endings") << QList<int>{0, 0, 2, 0, 0} << QList<int>{} << QList<int>{0, 1, 0, 2, 0} << QList<int>{0, 1, 2, 0, 3, 4};
        QTest::newRow("endings 1-3 and 4") << QList<int>{0, 2, 0, 0} << QList<int>{} << QList<int>{0, 7, 8, 0} << QList<int>{0, 1, 0, 1, 0, 1, 0, 2, 3};
        QTest::newRow("last ending closed") << QList<int>{0, 2, 2, 0} << QList<int>{} << QList<int>{0, 1, 2, 0} << QList<int>{0, 1, 0, 2, 3};
    }
    void repeats()
    {
        QFETCH(QList<int>, plays);
        QFETCH(QList<int>, starts);
        QFETCH(QList<int>, endings);
        QFETCH(QList<int>, expected);
        std::vector<Bar> bars(plays.size());
        for (int i = 0; i < plays.size(); i++)
        {
            bars[i].plays = plays[i];
            bars[i].endings = endings[i];
            bars[i].isRepeatStart = starts.contains(i);
        }
        const std::vector<int> order = GuitarPro::playedBars(bars);
        QCOMPARE(QList<int>(order.begin(), order.end()), expected);
    }

    void tempoOfEachRepeat() // it goes back to the one of the first bar
    {
        GuitarPro::Score s = score(tuning("bass4"), {{0, 0, 0}, {1, 0, 1}}, 2);
        s.tempo = 60;
        s.bars[1].tempos[0] = 120;
        s.bars[1].plays = 2;
        smf::MidiFile midifile;
        GuitarPro::write(s, midifile);
        const SharedNotes notes = notesOf(midifile);
        QCOMPARE(int(notes->size()), 4);
        const double expected[] = {0, 4, 6, 10};
        for (int i = 0; i < 4; i++) QVERIFY(std::abs((*notes)[i].start - expected[i]) < 0.001);
    }

    void tiedNotesAreOneNote()
    {
        GuitarPro::Score s = score(tuning("bass4"), {{0, 1, 3}, {0, 1, 3}, {0, 1, 3}});
        s.tempo = 60;
        s.tracks[0].bars[0][1].notes[0].isTied = true;
        smf::MidiFile midifile;
        GuitarPro::write(s, midifile);
        const SharedNotes notes = notesOf(midifile);
        QCOMPARE(int(notes->size()), 2);
        QVERIFY(std::abs((*notes)[0].end - 2) < 0.05);
    }

    void placesOfTheFileAreKept()
    {
        // D on the fifth fret of the A string: the open string would be chosen without the file
        smf::MidiFile midifile;
        GuitarPro::write(score(tuning("bass4"), {{0, 1, 5}, {0, 0, 10}}), midifile);
        const SharedNotes notes = notesOf(midifile);
        QCOMPARE(findTrack(midifile, 32, 39), 1);

        const Fingering same = findFingering(*notes, tuning("bass4"), 20, 0, 1);
        QCOMPARE(same.places[0].string, 1);
        QCOMPARE(same.places[0].fret, 5);
        QCOMPARE(same.places[1].string, 0);
        QCOMPARE(same.places[1].fret, 10);

        const Fingering five = findFingering(*notes, tuning("bass5"), 20, 0, 1); // there is one more string below
        QCOMPARE(five.places[0].string, 2);
        QCOMPARE(five.places[0].fret, 5);

        const Fingering transposed = findFingering(*notes, tuning("bass4"), 20, 2, 1);
        QCOMPARE(transposed.tuning[transposed.places[0].string] + transposed.places[0].fret, 40);
    }

    void tuningOfTheFileIsKept()
    {
        std::vector<int> dropD = tuning("bass4");
        dropD[0] = 26;
        smf::MidiFile midifile;
        GuitarPro::write(score(dropD, {{0, 0, 0}, {0, 1, 2}}), midifile);
        const Fingering fingering = findFingering(*notesOf(midifile), tuning("bass4"), 20, 0, 1);
        QVERIFY(fingering.tuning == dropD);
        QCOMPARE(fingering.places[0].fret, 0);
    }

    void anotherInstrumentUsesItsOwnStrings() // a guitar on a bass: the places are computed
    {
        smf::MidiFile midifile;
        GuitarPro::write(score(tuning("guitar"), {{0, 0, 0}}), midifile); // E2
        const Fingering fingering = findFingering(*notesOf(midifile), tuning("bass4"), 20, 0, 1);
        QVERIFY(fingering.tuning == tuning("bass4"));
        QCOMPARE(fingering.tuning[fingering.places[0].string] + fingering.places[0].fret, 40);
    }

    void damagedFilesAreRefused_data() { allFiles(); }
    void damagedFilesAreRefused() // or read, but without any crash nor endless loop
    {
        QFETCH(QString, name);
        const QByteArray original = content(name);
        smf::MidiFile midifile;
        QVERIFY(GuitarPro::read(original, midifile));
        const size_t number = notesOf(midifile)->size();
        for (int size : {0, 1, 4, 31, 100}) QVERIFY(!GuitarPro::read(original.left(size), midifile));
        if (GuitarPro::read(original.left(original.size() / 2), midifile)) QCOMPARE(notesOf(midifile)->size(), number); // the end may be useless

        std::mt19937 random(1); // always the same ones
        for (int i = 0; i < 60; i++)
        {
            QByteArray damaged = original;
            for (int j = 0; j < 4; j++) damaged[int(random() % damaged.size())] = char(random());
            GuitarPro::read(damaged, midifile);
        }
    }

    void otherArchivesAreNotSongs()
    {
        Sandbox sandbox;
        smf::MidiFile midifile;
        for (const char *name : {"photos.zip", "broken.gp"})
        {
            QFile file(sandbox.path(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("PK\x03\x04 something else");
            file.close();
            QVERIFY(!GameManager::readMIDIFile(midifile, file.fileName()));
        }
    }

    void isPlayedLikeAMidiFile()
    {
        Sandbox sandbox;
        GameManager m;
        load(m, FILES "/notes.gp5");
        QVERIFY(m.isMidiSelectedFileValid);
        QVERIFY(!m.measures.empty());
        play(m, 25);
        int count = 0;
        for (const auto &[pitch, number] : notesOn(RtMidiOut::sent())) count += number;
        QCOMPARE(count, 28);
    }
};

QTEST_MAIN(TestGuitarPro)
#include "tst_guitarpro.moc"
