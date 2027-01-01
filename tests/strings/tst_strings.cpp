// The instruments with strings: where the notes are played, and how they are shown
#include "testsupport.h"

#include <QCheckBox>
#include <QAction>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QPushButton>
#include <QSlider>

#include "displayarea.h"
#include "fingering.h"
#include "instrument.h"
#include "librarypanel.h"
#include "symphonium.h"

static const std::vector<int> bass = {28, 33, 38, 43}, guitar = {40, 45, 50, 55, 59, 64};

class TestStrings : public QObject
{
    Q_OBJECT

    // One note after the other
    static SongNotes line(const QList<int> &pitches, int track = 0)
    {
        SongNotes notes;
        for (int pitch : pitches) notes.push_back({track, pitch, notes.size() * 0.5, notes.size() * 0.5 + 0.4});
        return notes;
    }
    static SongNotes chord(const QList<int> &pitches)
    {
        SongNotes notes;
        for (int pitch : pitches) notes.push_back({0, pitch, 1, 2});
        return notes;
    }
    static void addProgram(smf::MidiFile &file, int track, int channel, int program) { file.addPatchChange(track, 0, channel, program); }

    static int countColor(const QImage &image, const QColor &color, const QRect &area)
    {
        int count = 0;
        for (int y = area.top(); y <= area.bottom(); y++)
            for (int x = area.left(); x <= area.right(); x++)
            {
                const QColor c = image.pixelColor(x, y);
                if (std::abs(c.red() - color.red()) + std::abs(c.green() - color.green()) + std::abs(c.blue() - color.blue()) < 12) count++;
            }
        return count;
    }
    // The 4-string bass with its 20 frets, on a widget of 1096 x 640: each fret is 49.3 px wide, the neck starts at y = 452
    static QImage draw(GameManager &m)
    {
        m.options.instrument = "bass4";
        m.options.onlySongFrets = false;
        DisplayArea area;
        area.resize(1096, 640);
        area.getParamsFromManager(&m);
        return area.grab().toImage();
    }
    static QRect cell(int string, int fret) // the middle of a fret on a string, without the line of the string
    {
        const double width = (1096 - 110) / 20., gap = 640 / 4. / 4, top = 640 - 640 / 4. - 28;
        return QRect(96 + (fret - 1) * width + 10, top + string * gap + gap * 0.22, width - 20, gap * 0.16);
    }
    static QColor colorOf(int string) { return Instrument::find("bass4").strings[string].color; }

private slots:
    void everyNoteIsAtItsPitch_data()
    {
        QTest::addColumn<QString>("id");
        for (const Instrument &instrument : Instrument::all()) if (instrument.hasStrings()) QTest::newRow(qPrintable(instrument.id)) << instrument.id;
    }
    void everyNoteIsAtItsPitch()
    {
        QFETCH(QString, id);
        std::vector<int> tuning;
        for (const Instrument::String &string : Instrument::find(id).strings) tuning.push_back(string.pitch);
        QVERIFY(std::is_sorted(tuning.begin(), tuning.end()));

        QList<int> pitches;
        for (int pitch = tuning.front() - 2; pitch <= tuning.back() + Instrument::maxFret + 2; pitch++) pitches << pitch;
        const std::vector<Place> places = findPlaces(line(pitches), tuning, Instrument::maxFret);
        for (int i = 0; i < pitches.size(); i++)
        {
            const bool exists = i >= 2 && i < pitches.size() - 2;
            QCOMPARE(places[i].isValid(), exists);
            if (!exists) continue;
            QVERIFY(places[i].fret >= 0 && places[i].fret <= Instrument::maxFret);
            QCOMPARE(tuning[places[i].string] + places[i].fret, pitches[i]);
        }
    }

    void handStaysInPlace()
    {
        // A major scale from the C of the third fret: no need to move
        const std::vector<Place> places = findPlaces(line({36, 38, 40, 41, 43, 45, 47, 48}), bass, 20);
        for (const Place &place : places) QVERIFY2(place.fret <= 5, qPrintable(QString::number(place.fret)));

        // the hand also stays in place higher on the neck
        const std::vector<Place> high = findPlaces(line({57, 60, 62, 60, 57, 55, 57}), bass, 20);
        int lowest = 20, highest = 0;
        for (const Place &place : high) { lowest = std::min(lowest, place.fret); highest = std::max(highest, place.fret); }
        QVERIFY(highest - lowest <= 5);
    }

    void chordsUseOneStringForEachNote()
    {
        const std::vector<Place> places = findPlaces(chord({40, 47, 52, 56, 59, 64}), guitar, 20); // E major
        const int frets[] = {0, 2, 2, 1, 0, 0};
        for (int i = 0; i < 6; i++)
        {
            QCOMPARE(places[i].string, i);
            QCOMPARE(places[i].fret, frets[i]);
        }
    }

    void impossibleChordsAreSimplified()
    {
        const std::vector<Place> places = findPlaces(chord({28, 29, 45}), bass, 20); // E and F exist only on the lowest string
        QVERIFY(places[0].isValid());
        QVERIFY(!places[1].isValid());
    }

    void unisonIsPlayedOnce()
    {
        const std::vector<Place> places = findPlaces(chord({40, 40}), bass, 20);
        QVERIFY(places[0].isValid());
        QCOMPARE(places[1].string, places[0].string);
        QCOMPARE(places[1].fret, places[0].fret);
    }

    void transpositionAndTrackAreFollowed()
    {
        SongNotes notes = line({27, 30});
        notes.push_back({1, 40, 0, 1});
        const std::vector<Place> places = findPlaces(notes, bass, 20, 1, 0);
        QCOMPARE(places[0].fret, 0); // 27 does not exist, 28 does
        QCOMPARE(places[1].fret, 3);
        QVERIFY(!places[2].isValid()); // another track
    }

    void percussionsAreNotOnTheNeck()
    {
        SongNotes notes = line({36, 36});
        notes[0].channel = 9;
        const std::vector<Place> places = findPlaces(notes, bass, 20);
        QVERIFY(!places[0].isValid());
        QVERIFY(places[1].isValid());
    }

    void notesAreReadLikeTheyArePlayed()
    {
        Sandbox sandbox;
        GameManager m;
        load(m, writeMidi(sandbox.path("a.mid"), {{0, 0, 1, 40}}, 1, [](smf::MidiFile &f) { f.addNoteOn(0, 2000, 9, 38, 101); f.addNoteOff(0, 2100, 9, 38, 0); }));
        QCOMPARE(m.songNotes->size(), size_t(2));
        size_t index = 0;
        for (int j = 0; j < m.midifile[0].getEventCount(); j++)
        {
            const smf::MidiEvent &event = m.midifile[0][j];
            if (!event.isNoteOn()) continue;
            const SongNote &note = (*m.songNotes)[index++];
            QCOMPARE(note.channel, event.getChannel());
            QCOMPARE(note.velocity, event.getP2());
            QCOMPARE(note.transposed(5), GameManager::transposed(event, 5));
        }
        QVERIFY((*m.songNotes)[1].isPercussion());
    }

    void aLongSongIsFast()
    {
        QList<int> pitches;
        for (int i = 0; i < 5000; i++) pitches << 28 + (i * 7) % 36;
        QElapsedTimer timer;
        timer.start();
        findPlaces(line(pitches), bass, 20);
        QVERIFY2(timer.elapsed() < 1000, qPrintable(QString::number(timer.elapsed())));
    }

    void noteFillsItsFrameWhenItIsPlayed()
    {
        Sandbox sandbox;
        GameManager m;
        load(m, writeMidi(sandbox.path("a.mid"), {{0, 2, 3, 36}})); // C: third fret of the A string, or 8th of the E string
        const Place place = findPlaces(*m.songNotes, bass, 20)[0];
        const QRect there = cell(place.string, place.fret);

        m.songTime = 2.5;
        QVERIFY(countColor(draw(m), colorOf(place.string), there) > there.width() * there.height() * 0.5);
        m.songTime = 0; // still far
        QCOMPARE(countColor(draw(m), colorOf(place.string), there), 0);
        m.songTime = 4; // finished
        QCOMPARE(countColor(draw(m), colorOf(place.string), there), 0);
    }

    void wrongNoteIsRed()
    {
        Sandbox sandbox;
        GameManager m;
        load(m, writeMidi(sandbox.path("a.mid"), {{0, 2, 3, 36}}));
        m.songTime = 1.9;
        const Place place = closestPlace(37, bass, 20, findPlaces(*m.songNotes, bass, 20)[0]);
        const QRect there = cell(place.string, place.fret);
        const QColor red(220, 30, 30);
        QCOMPARE(countColor(draw(m), red, there), 0);
        m.currPressedNotes = m.wrongNotes = {37};
        QVERIFY(countColor(draw(m), red, there) > there.width() * there.height() * 0.5);
    }

    void allInstrumentsAreDrawnInAllSizes()
    {
        Sandbox sandbox;
        GameManager m;
        const QString song = writeMidi(sandbox.path("a.mid"), {{0, 0, 1, 28}, {0, 1, 2, 64}, {0, 1, 2, 5}, {0, 2, 3, 120}});
        for (const QString &path : {QString(), song})
        {
            if (!path.isEmpty()) load(m, path);
            for (const Instrument &instrument : Instrument::all())
                for (const QSize &size : {QSize(1, 1), QSize(120, 90), QSize(300, 2000), QSize(2500, 300)})
                {
                    m.options.instrument = instrument.id;
                    m.currPressedNotes = {0, 30, 64, 127};
                    m.songTime = 0.5;
                    DisplayArea area;
                    area.resize(size);
                    area.getParamsFromManager(&m);
                    QVERIFY(!area.grab().isNull());
                }
        }
    }

    void trackOfTheInstrumentIsFound()
    {
        Sandbox sandbox;
        GameManager m;
        load(m, writeMidi(sandbox.path("a.mid"), {{1, 0, 1, 60}, {2, 0, 1, 30}}, 3, [](smf::MidiFile &f) { addProgram(f, 1, 0, 0); addProgram(f, 2, 0, 33); }));
        QCOMPARE(findTrack(m.midifile, 32, 39), 2);
        QCOMPARE(findTrack(m.midifile, 24, 31), -1);
    }

    void instrumentIsChosenAndSaved()
    {
        Sandbox sandbox;
        const QString song = writeMidi(sandbox.path("a.mid"), {{1, 0, 1, 60}, {2, 0, 1, 30}}, 3, [](smf::MidiFile &f) { addProgram(f, 1, 0, 0); addProgram(f, 2, 0, 33); });
        {
            GameOptions options;
            options.fileLibrary << song;
            QVERIFY(options.saveConfig());
        }
        Symphonium window;
        QComboBox *instrument = window.findChild<QComboBox *>("instrument");
        QCheckBox *frets = window.findChild<QCheckBox *>("onlySongFrets");
        QCOMPARE(instrument->currentData().toString(), QString("piano"));
        QVERIFY(!frets->isEnabled());

        instrument->setCurrentIndex(instrument->findData("bass5"));
        emit instrument->activated(instrument->currentIndex());
        QVERIFY(frets->isEnabled());
        window.close();

        GameOptions options;
        options.loadConfig();
        QCOMPARE(options.instrument, QString("bass5"));
    }

    // ---- Display studio ----

    void everySettingChangesTheDisplay_data()
    {
        QTest::addColumn<int>("setting");
        QTest::addColumn<double>("time");
        int i = 0;
        for (const char *name : {"closing frame", "perspective", "squeezed height", "size of the neck", "shadows", "lowest string", "acceleration"}) QTest::newRow(name) << i++ << 1.7;
    }
    void everySettingChangesTheDisplay()
    {
        QFETCH(int, setting);
        QFETCH(double, time);
        Sandbox sandbox;
        GameManager m;
        load(m, writeMidi(sandbox.path("a.mid"), {{0, 2, 3, 36}, {0, 4, 5, 45}}));
        m.songTime = time;
        const QImage before = draw(m);
        NeckStyle &neck = m.options.neck;
        switch (setting)
        {
        case 0: neck.closingFrame = false; break;
        case 1: neck.perspective = 30; break;
        case 2: neck.squeezedHeight = false; break;
        case 3: neck.neckPart = 6; break;
        case 4: neck.shadows = 0; break;
        case 5: neck.lowestOnTop = false; break;
        case 6: neck.acceleration = 0; break;
        }
        QVERIFY(draw(m) != before);
    }

    // Whatever the settings, a note has to be exactly in its place when it is played
    void noteArrivesInItsPlaceWithAllSettings()
    {
        Sandbox sandbox;
        GameManager m;
        load(m, writeMidi(sandbox.path("a.mid"), {{0, 2, 3, 36}}));
        const Place place = findPlaces(*m.songNotes, bass, 20)[0];
        const QRect there = cell(place.string, place.fret);
        for (int perspective : {0, 50, 100})
            for (int acceleration : {0, 100})
                for (bool isSqueezed : {false, true})
                {
                    m.options.neck.perspective = perspective;
                    m.options.neck.acceleration = acceleration;
                    m.options.neck.squeezedHeight = isSqueezed;
                    m.songTime = 2.01;
                    QVERIFY(countColor(draw(m), colorOf(place.string), there) > there.width() * there.height() * 0.5);
                }
    }

    void studio()
    {
        Sandbox sandbox;
        {
            GameOptions options;
            options.instrument = "bass4";
            QVERIFY(options.saveConfig());
        }
        {
            Symphonium window;
            window.show();
            QWidget *studio = window.findChild<QWidget *>("displayStudio"), *library = window.findChild<QWidget *>("libraryPanel"), *display = window.findChild<QWidget *>("displayArea");
            QPushButton *button = window.findChild<QPushButton *>("displayButton");
            const auto refresh = [&]() { QMetaObject::invokeMethod(&window, "update", Qt::DirectConnection); };
            refresh();
            const QImage empty = display->grab().toImage();
            QVERIFY(!studio->isVisible() && library->isVisible());

            button->click();
            QVERIFY(studio->isVisible() && !library->isVisible());
            refresh();
            const QImage first = display->grab().toImage();
            QVERIFY(first != empty); // an example, although no song was chosen
            QTest::qWait(100);
            QVERIFY(display->grab().toImage() != first); // it moves

            const auto choose = [&](const char *name, int i) { studio->findChild<QWidget *>(name)->findChildren<QPushButton *>()[i]->click(); };
            choose("styles", 2);
            QVERIFY(!studio->findChild<QWidget *>("closingFrame")->findChildren<QPushButton *>()[1]->isChecked());
            choose("neckPart", 0);
            choose("lowestOnTop", 1);
            studio->findChild<QSlider *>("shadows")->setValue(70);
            for (QPushButton *style : studio->findChild<QWidget *>("styles")->findChildren<QPushButton *>()) QVERIFY(!style->isChecked());

            // the same setting in two places
            studio->findChild<QSlider *>("studioVisibleTime")->setValue(15);
            QCOMPARE(window.findChild<QDoubleSpinBox *>("visibleTime")->value(), 7.5);
            window.findChild<QDoubleSpinBox *>("visibleTime")->setValue(3);
            QCOMPARE(studio->findChild<QSlider *>("studioVisibleTime")->value(), 6);

            window.findChild<QAction *>("actionLibrary_Panel")->trigger(); // gives its place back to the library
            QVERIFY(!studio->isVisible() && library->isVisible() && !button->isChecked());

            button->click();
            QComboBox *instrument = window.findChild<QComboBox *>("instrument");
            instrument->setCurrentIndex(instrument->findData("piano"));
            emit instrument->activated(instrument->currentIndex());
            QVERIFY(!studio->isVisible() && library->isVisible() && !button->isVisible());
            window.close();
        }
        GameOptions options;
        options.loadConfig();
        QVERIFY(!options.neck.closingFrame && !options.neck.lowestOnTop);
        QCOMPARE(options.neck.neckPart, 6);
        QCOMPARE(options.neck.shadows, 70);
        QCOMPARE(options.neck.perspective, 80);
    }

    // The passage is repeated only on the screen, and the panel follows the modes, the songs and the full screen
    void studioWithASong()
    {
        Sandbox sandbox;
        const QString path = writeMidi(sandbox.path("a.mid"), {{0, 0, 1, 36}, {0, 1, 2, 45}, {0, 2, 9, 40}}), other = writeMidi(sandbox.path("b.mid"), {{0, 5, 6, 41}});
        GameOptions options;
        options.instrument = "bass4";
        options.showLibrary = false;
        options.MIDIinPortName = "Keyboard";
        options.MIDIoutPortName = "Synth";
        QVERIFY(options.saveConfig());
        Symphonium window;
        window.show();
        QWidget *studio = window.findChild<QWidget *>("displayStudio"), *library = window.findChild<QWidget *>("libraryPanel"), *display = window.findChild<QWidget *>("displayArea");
        QPushButton *button = window.findChild<QPushButton *>("displayButton");
        QSlider *position = window.findChild<QSlider *>("slider");
        const auto select = [&](const QString &song) { emit window.findChild<LibraryPanel *>("libraryPanel")->songSelected(song); };
        const auto refresh = [&]() { QMetaObject::invokeMethod(&window, "update", Qt::DirectConnection); return display->grab().toImage(); };
        select(path);
        const int before = (refresh(), position->value());

        button->click();
        RtMidiOut::clearSent();
        const QImage first = refresh();
        QTest::qWait(200);
        QVERIFY(refresh() != first);
        QCOMPARE(position->value(), before);
        for (const MidiMsg &msg : RtMidiOut::sent()) QVERIFY(!isNoteOn(msg));
        select(other);
        QVERIFY(studio->isVisible() && !refresh().isNull());

        window.setWindowState(Qt::WindowFullScreen);
        QVERIFY(!studio->isVisible() && !library->isVisible());
        window.setWindowState(Qt::WindowNoState);
        QVERIFY(studio->isVisible());

        const QList<QAbstractButton *> modes = window.findChild<QWidget *>("modes")->findChildren<QAbstractButton *>();
        modes[3]->click(); // the review has its own panel
        QVERIFY(!studio->isVisible() && !button->isVisible());
        modes[0]->click();
        QVERIFY(!studio->isVisible() && !library->isVisible() && button->isVisible()); // the library stays hidden
        button->click();
        QVERIFY(studio->isVisible());
    }

    void damagedNeckSettingsAreCorrected()
    {
        Sandbox sandbox;
        GameOptions options;
        options.neck = {true, 900, true, 0, -5, true, 1000};
        QVERIFY(options.saveConfig());
        GameOptions loaded;
        loaded.loadConfig();
        QVERIFY(loaded.neck == NeckStyle({true, 100, true, 3, 0, true, 100}));
    }

    void unknownInstrumentIsAPiano() { QCOMPARE(Instrument::find("theremin").id, QString("piano")); }

    // ---- Exercises given with the application ----

    void exercisesKeepTheirPlaces_data()
    {
        QTest::addColumn<QString>("path");
        const QFileInfoList files = QDir(LIBRARY "/Bass exercises").entryInfoList({"*.mid"});
        QCOMPARE(int(files.size()), 12);
        for (const QFileInfo &file : files) QTest::newRow(qPrintable(file.baseName())) << file.filePath();
    }
    void exercisesKeepTheirPlaces()
    {
        QFETCH(QString, path);
        smf::MidiFile midifile;
        QVERIFY(GameManager::readMIDIFile(midifile, path));
        midifile.doTimeAnalysis();
        midifile.linkNotePairs();
        const SharedNotes notes = readNotes(midifile);
        QCOMPARE(findTrack(midifile, 32, 39), 0);
        QVERIFY(notes->size() >= 30);

        std::vector<int> tuning;
        for (const Instrument::String &string : Instrument::find("bass4").strings) tuning.push_back(string.pitch);
        const Fingering fingering = findFingering(*notes, tuning, 20, 0, 0);
        QVERIFY(fingering.tuning == tuning);
        for (size_t i = 0; i < notes->size(); i++)
        {
            const SongNote &note = (*notes)[i];
            QCOMPARE(fingering.places[i].string, note.string);
            QCOMPARE(fingering.places[i].fret, note.fret);
            QCOMPARE(tuning[note.string] + note.fret, note.pitch);
            QVERIFY(note.fret >= 0 && note.fret <= 12);
            if (i > 0) QVERIFY(note.start >= (*notes)[i - 1].end);
        }
        QCOMPARE(std::lround(midifile.getFileDurationInQuarters()) % 4, 0L); // whole bars
    }
};

QTEST_MAIN(TestStrings)
#include "tst_strings.moc"
