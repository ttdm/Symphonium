// Each test is named after a bug; it must fail without the fix.
#include <QtTest>
#include <QApplication>
#include <QMessageBox>
#include <QSlider>
#include <QStandardPaths>
#include <QTableWidget>

#include <cmath>
#include <functional>
#include <map>

#include "symphonium.h"
#include "ui_symphonium.h"

static bool isOn(const MidiMsg &m) { return m.size() == 3 && (m[0] & 0xf0) == 0x90 && m[2] > 0; }
static bool isOff(const MidiMsg &m) { return m.size() == 3 && ((m[0] & 0xf0) == 0x80 || ((m[0] & 0xf0) == 0x90 && m[2] == 0)); }

//number of "note on" sent for each pitch
static std::map<int, int> notesOn(const std::vector<MidiMsg> &sent)
{
    std::map<int, int> count;
    for (const MidiMsg &m : sent) if (isOn(m)) count[m[1]]++;
    return count;
}

//notes that a synthesizer would still be playing after receiving these messages
static std::set<int> sounding(const std::vector<MidiMsg> &sent)
{
    std::set<int> notes;
    for (const MidiMsg &m : sent)
    {
        if (isOn(m)) notes.insert((m[0] & 0x0f) * 128 + m[1]);
        if (isOff(m)) notes.erase((m[0] & 0x0f) * 128 + m[1]);
        if (m.size() == 3 && (m[0] & 0xf0) == 0xb0 && m[1] == 123)
            for (int n = 0; n < 128; n++) notes.erase((m[0] & 0x0f) * 128 + n);
    }
    return notes;
}

struct Note { int track; double start; double end; int pitch; };

class Tests : public QObject
{
    Q_OBJECT

    QScopedPointer<QTemporaryDir> dir;
    QTimer dialogCloser;
    QStringList dialogs; //texts of the message boxes that were opened

    //write a MIDI file, times are in seconds
    QString midi(const QList<Note> &notes, int tracks = 1, std::function<void(smf::MidiFile &)> extra = {}, const QString &name = "song.mid")
    {
        smf::MidiFile file;
        file.setTicksPerQuarterNote(1000);
        if (tracks > 1) file.addTracks(tracks - 1);
        file.addTempo(0, 0, 60); // 1 tick = 1 ms
        for (const Note &n : notes)
        {
            file.addNoteOn(n.track, std::lround(n.start * 1000), 0, n.pitch, 80);
            file.addNoteOff(n.track, std::lround(n.end * 1000), 0, n.pitch, 0);
        }
        if (extra) extra(file);
        file.sortTracks();
        std::ostringstream out;
        file.write(out);
        QFile f(dir->filePath(name));
        if (!f.open(QIODevice::WriteOnly)) qFatal("cannot write the test file");
        f.write(QByteArray::fromStdString(out.str()));
        return f.fileName();
    }

    void load(GameManager &m, const QString &path)
    {
        m.createRTMIDIobjects();
        m.isMIDIDeviceReady = true;
        m.selectMIDIFile(path);
        m.midiout->sent.clear();
        m.isMIDIPlaying = true;
    }
    void play(GameManager &m, double seconds) { for (int i = 0; i < std::lround(seconds / 0.004); i++) m.advance(0.004); }

    void press(GameManager &m, int note) { m.midiin->queue.push_back({144, (unsigned char)note, 80}); m.readMIDIin(); }
    void release(GameManager &m, int note) { m.midiin->queue.push_back({128, (unsigned char)note, 0}); m.readMIDIin(); }
    void learn(GameManager &m, const QList<Note> &notes, int tracks = 1)
    {
        load(m, midi(notes, tracks));
        m.gameMode = 1;
        m.songTime = 0;
    }
    bool redKey(Symphonium &w, double height = 0.9) //true if a key of the piano is displayed in red at this height (0 = top)
    {
        w.update();
        const QImage image = w.ui->displayArea->grab().toImage();
        int red = 0;
        for (int y = image.height() * height; y < image.height(); y++)
            for (int x = 0; x < image.width(); x++)
            {
                const QColor c = image.pixelColor(x, y);
                if (c.red() > 180 && c.green() < 90 && c.blue() < 90) red++;
            }
        return red > 20;
    }

    QTableWidget *table(Symphonium &w) { return w.findChild<QTableWidget *>("libraryTableWidget"); }
    void open(Symphonium &w, const QString &path)
    {
        QVERIFY(w.addFileTolib(path));
        table(w)->setCurrentCell(table(w)->rowCount() - 2, 0);
        QVERIFY(w.manager.isMidiSelectedFileValid);
        w.manager.midiout->sent.clear();
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        connect(&dialogCloser, &QTimer::timeout, this, [this]() {
            QWidget *dialog = QApplication::activeModalWidget();
            if (!dialog) return;
            if (auto *box = qobject_cast<QMessageBox *>(dialog)) dialogs << box->text();
            dialog->close();
        });
        dialogCloser.start(20);
    }
    void init()
    {
        dir.reset(new QTemporaryDir);
        QVERIFY(QDir::setCurrent(dir->path()));
        QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/symphonium").removeRecursively();
        RtMidiIn::ports = {"Keyboard"};
        RtMidiOut::ports = {"Synth"};
        dialogs.clear();
    }
    void cleanup() { QDir::setCurrent(QDir::rootPath()); }

    // ---- Critical ----

    void C1_keyReleasedAfterLoop_data()
    {
        QTest::addColumn<int>("status");
        QTest::newRow("note off") << 128;
        QTest::newRow("note on, velocity 0") << 144;
    }
    void C1_keyReleasedAfterLoop()
    {
        QFETCH(int, status);
        GameManager m;
        m.createRTMIDIobjects();
        m.isMIDIDeviceReady = true;
        m.midiin->queue.push_back({144, 60, 80});
        m.update();
        QCOMPARE(m.currPressedNotes.size(), size_t(1));
        m.currPressedNotes.clear(); // what a loop or a new song does
        m.midiin->queue.push_back({(unsigned char)status, 60, 0});
        m.update();
        QVERIFY(m.currPressedNotes.empty());
    }

    void C2_volumeOnManyTracks()
    {
        GameManager m;
        load(m, midi({{0, 1, 2, 60}}, 24, [](smf::MidiFile &f) {
            for (int t = 0; t < 24; t++) f.addController(t, 500, 3, 7, 100 + t % 4);
        }));
        m.transpose = 0;
        m.restreamMIDIIn = false;
        m.isIntervalOn = false;
        play(m, 4);
        QCOMPARE(m.transpose, 0);
        QCOMPARE(m.restreamMIDIIn, false);
        QCOMPARE(m.isIntervalOn, false);
        QCOMPARE(int(m.lastMIDIVolume[3]), 103);
        for (int c = 0; c < 16; c++) if (c != 3) QCOMPARE(int(m.lastMIDIVolume[c]), 64);
    }

    void C3_midiWithoutNotes()
    {
        Symphonium w;
        open(w, midi({}));
        w.update();
        QVERIFY(!w.grab().isNull());
    }

    void C4_moreTracksThanColors()
    {
        Symphonium w;
        QList<Note> notes;
        for (int t = 0; t < 20; t++) notes << Note{t, 0, 2, 40 + t};
        open(w, midi(notes, 20));
        w.update();
        QVERIFY(!w.grab().isNull());
    }

    void C4_moreColorsInSettingsThanTracks()
    {
        GameOptions saved;
        for (int i = 0; i < 50; i++) saved.MIDINoteColors << QColor(1, 2, 3);
        saved.saveConfig();
        GameOptions loaded;
        loaded.loadConfig();
        QCOMPARE(loaded.MIDINoteColors.size(), 9);
    }

    // ---- Playing ----

    void U1_tempo()
    {
        GameManager m;
        load(m, midi({{0, 59, 60, 60}}));
        m.songTime = 0;
        QElapsedTimer clock;
        clock.start();
        m.qtime.restart();
        while (clock.elapsed() < 1000) { QThread::usleep(1500); m.update(); }
        const double real = clock.nsecsElapsed() / 1e9;
        QVERIFY2(std::abs(m.songTime - real) < 0.02, qPrintable(QString("%1 s played in %2 s").arg(m.songTime).arg(real)));
    }

    void U2_sliderDoesNotReplayNotes()
    {
        Symphonium w;
        QList<Note> notes;
        for (int i = 0; i < 100; i++) notes << Note{0, 0.1 + i * 0.02, 0.11 + i * 0.02, 20 + i};
        notes << Note{0, 99, 100, 10}; // long song = big slider steps
        open(w, midi(notes));
        w.manager.songTime = 0;
        w.manager.qtime.restart();
        w.manager.isMIDIPlaying = true;
        for (int i = 0; i < 5000 && w.manager.songTime < 2.3; i++) { QThread::msleep(2); w.update(); }
        const auto count = notesOn(w.manager.midiout->sent);
        QCOMPARE(count.size(), size_t(100));
        for (const auto &c : count) QCOMPARE(c.second, 1);
    }

    void U16_pausedPositionDoesNotDrift()
    {
        Symphonium w;
        open(w, midi({{0, 1, 61.3, 60}}));
        auto *slider = w.findChild<QSlider *>("slider");
        for (int k = 1; k <= 1000; k += 7)
        {
            slider->setValue(k); // the user moves the cursor
            const double wanted = w.manager.songTime;
            QVERIFY(std::abs(wanted - k / 1000. * w.manager.songDuration) < 1e-6);
            for (int i = 0; i < 10; i++) w.update();
            QCOMPARE(slider->value(), k);
            QCOMPARE(w.manager.songTime, wanted);
        }
    }

    void U3_learnDoesNotRepeatTheOtherHandWhileWaiting()
    {
        GameManager m;
        QList<Note> notes = {{0, 1, 2, 60}, {1, 1.5, 2, 39}};
        for (int i = 0; i < 10; i++) notes << Note{1, 0.99 + i * 0.001, 2, 40 + i}; // some are played just before waiting
        load(m, midi(notes, 2));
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

    void U5_intervalOnly_data()
    {
        QTest::addColumn<int>("mode");
        QTest::newRow("listen") << 0;
        QTest::newRow("learn") << 1;
        QTest::newRow("play") << 2;
    }
    void U5_intervalOnly()
    {
        QFETCH(int, mode);
        GameManager m;
        QList<Note> notes;
        for (int i = 0; i < 40; i++) notes << Note{1, i * 0.5 + 0.1, i * 0.5 + 0.3, 30 + i};
        notes << Note{0, 3.2, 3.4, 90}; // in learn mode: outside the interval, must not be waited for
        load(m, midi(notes, 2));
        m.gameMode = mode;
        m.selectedTrack = mode == 0 ? 0 : 1;
        m.isIntervalOn = true;
        m.intInitTime = 5;
        m.intFinalTime = 10;
        m.songTime = 2.5;
        play(m, 9); // 2.5 s before, 5 s, and not yet the next loop
        const auto count = notesOn(m.midiout->sent);
        for (int i = 0; i < 40; i++)
        {
            const double t = i * 0.5 + 0.1;
            const int expected = t >= 5 && t <= 10 ? 1 : 0;
            QVERIFY2((count.count(30 + i) ? count.at(30 + i) : 0) == expected, qPrintable(QString("note at %1 s").arg(t)));
        }
    }

    void U14_noteAtZeroWithoutDelay()
    {
        GameManager m;
        m.options.timeB4Restart = 0;
        load(m, midi({{0, 0, 0.5, 60}, {0, 0.5, 1, 62}}));
        play(m, 1.3);
        auto count = notesOn(m.midiout->sent);
        QVERIFY(count[60] >= 1);
        QCOMPARE(count[62], 1);
        play(m, 1); // the song loops
        QCOMPARE(notesOn(m.midiout->sent)[60], 3); // at 0 s, about 1 s and about 2 s
    }

    void library_everyNoteIsPlayedOnce()
    {
        int files = 0;
        QDirIterator it(QFINDTESTDATA("../MIDIlibrary"), {"*.mid"}, QDir::Files, QDirIterator::Subdirectories);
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
            for (const MidiMsg &msg : m.midiout->sent) if (isOn(msg)) sent++;
            QVERIFY2(sent == expected && sounding(m.midiout->sent).empty(), qPrintable(QString("%1: %2 notes, %3 sent").arg(path).arg(expected).arg(sent)));
            files++;
        }
        QVERIFY(files > 0);
    }

    // ---- Learn mode ----

    void learn_repeatedNoteNeedsANewPress()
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

    void learn_wrongNoteHeldDoesNotCountLater()
    {
        GameManager m;
        learn(m, {{0, 1, 1.5, 60}, {0, 3, 3.5, 62}});
        play(m, 0.9);
        press(m, 62); // wrong: 60 is expected
        press(m, 60);
        play(m, 4);
        QVERIFY(m.songTime > 2.9 && m.songTime < 3.01);
    }

    void learn_heldKeyDoesNotCountAfterAJump()
    {
        GameManager m;
        learn(m, {{0, 1, 1.5, 60}});
        play(m, 0.9);
        press(m, 60);
        m.silence(); // called by every jump
        m.songTime = 0;
        play(m, 2);
        QVERIFY(m.songTime < 1.01);
    }

    void learn_chordCanBeRolled()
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

    void learn_chordNeedsAllItsNotes()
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

    void learn_playingSlightlyEarly()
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

    void learn_unisonBetweenTracksNeedsOnePress()
    {
        GameManager m;
        learn(m, {{0, 1, 1.5, 60}, {1, 1.015, 1.5, 60}}, 2);
        play(m, 1.2);
        press(m, 60);
        play(m, 0.5);
        QVERIFY(m.songTime > 1.4);
    }

    void learn_wrongNotesAreRed_data()
    {
        QTest::addColumn<int>("note");
        QTest::addColumn<bool>("red");
        QTest::newRow("right") << 60 << false;
        QTest::newRow("wrong, white key") << 62 << true;
        QTest::newRow("wrong, black key") << 61 << true;
        QTest::newRow("wrong, left of the displayed keys") << 30 << true;
        QTest::newRow("wrong, right of the displayed keys") << 100 << true;
    }
    void learn_wrongNotesAreRed()
    {
        QFETCH(int, note);
        QFETCH(bool, red);
        Symphonium w;
        open(w, midi({{0, 3, 3.5, 60}, {0, 9, 10, 55}, {0, 9, 10, 72}}));
        w.manager.gameMode = 1;
        w.manager.songTime = 0;
        w.manager.isMIDIPlaying = true;
        QVERIFY(!redKey(w));
        press(w.manager, note);
        QCOMPARE(redKey(w, note == 61 ? 0.8 : 0.9), red); // the black keys are shorter
        release(w.manager, note);
        QVERIFY(!redKey(w));
        play(w.manager, 4);
        QVERIFY(w.manager.songTime < 3.01);
        press(w.manager, 60); // a wrong note does not block
        play(w.manager, 0.5);
        QVERIFY(w.manager.songTime > 3.4);
    }

    void learn_goodPlayerIsNeverBlocked()
    {
        int files = 0;
        QDirIterator it(QFINDTESTDATA("../MIDIlibrary/1 Intermediate 1"), {"*.mid"}, QDir::Files);
        while (it.hasNext())
        {
            const QString path = it.next();
            GameManager m;
            load(m, path);
            m.gameMode = 1;
            //each note is pressed 0.05 s early; notes of the same pitch in unison are pressed once
            std::set<std::pair<double, int>> presses;
            std::map<int, double> last;
            for (const auto &note : m.notesToLearn(-1, 1e9))
            {
                if (last.count(note.second) && note.first - last[note.second] < 0.03) continue;
                last[note.second] = note.first;
                presses.insert({note.first - 0.05, note.second});
            }
            m.songTime = -0.1;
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

    void learn_noRedInOtherSituations()
    {
        Symphonium w;
        open(w, midi({{0, 1, 2, 60}, {0, 1, 2, 72}}));
        press(w.manager, 62); // not playing
        QVERIFY(!redKey(w));
        release(w.manager, 62);
        w.manager.isMIDIPlaying = true; // listen
        press(w.manager, 62);
        QVERIFY(!redKey(w));
    }

    // ---- MIDI messages ----

    void U13_transposeOutOfRange()
    {
        GameManager m;
        load(m, midi({{0, 0.1, 0.5, 120}, {0, 0.1, 0.5, 5}, {0, 0.1, 0.5, 60}}));
        for (int transpose : {50, -50})
        {
            m.transpose = transpose;
            m.songTime = 0;
            play(m, 0.6);
        }
        for (const MidiMsg &msg : m.midiout->sent) for (size_t i = 1; i < msg.size(); i++) QVERIFY(msg[i] < 128);
        const auto count = notesOn(m.midiout->sent);
        QVERIFY(count.count(110) && count.count(10) && count.count(70) && count.count(55));
        QCOMPARE(count.size(), size_t(4));
    }

    void U13_learnDoesNotWaitForImpossibleNotes()
    {
        GameManager m;
        load(m, midi({{0, 0.5, 1, 120}, {0, 2, 3, 60}}));
        m.gameMode = 1;
        m.transpose = 50;
        m.songTime = 0;
        play(m, 1);
        QVERIFY(m.songTime > 0.9);
    }

    void U13_sysexIsComplete()
    {
        const std::vector<unsigned char> gmReset = {0xF0, 0x7E, 0x7F, 0x09, 0x01, 0xF7};
        GameManager m;
        load(m, midi({{0, 1, 2, 60}}, 1, [&](smf::MidiFile &f) {
            std::vector<unsigned char> data = gmReset;
            f.addEvent(0, 500, data);
        }));
        play(m, 4);
        int complete = 0;
        for (const MidiMsg &msg : m.midiout->sent) if (msg[0] == 0xF0) { QVERIFY(msg == gmReset); complete++; }
        QCOMPARE(complete, 1);
    }

    void U9_noStuckNotes_data()
    {
        QTest::addColumn<QString>("action");
        for (const char *a : {"pause", "stop", "forward", "back", "slider", "transpose", "track", "mode", "song", "empty row"}) QTest::newRow(a) << QString(a);
    }
    void U9_noStuckNotes()
    {
        QFETCH(QString, action);
        Symphonium w;
        QVERIFY(w.addFileTolib(midi({{0, 5, 6, 70}}, 1, {}, "other.mid")));
        open(w, midi({{0, 1, 9, 60}, {0, 1, 9, 64}, {0, 9, 20, 65}}));
        w.manager.songTime = 0;
        w.manager.isMIDIPlaying = true;
        play(w.manager, 2);
        QCOMPARE(sounding(w.manager.midiout->sent).size(), size_t(2));

        if (action == "pause") w.on_actionPlay_Pause_triggered();
        if (action == "stop") w.on_actionStop_triggered();
        if (action == "forward") w.on_actionSkip_Fwd_triggered();
        if (action == "back") w.on_actionSkip_Back_triggered();
        if (action == "slider") w.findChild<QSlider *>("slider")->setValue(900);
        if (action == "transpose") w.setTranspose(3);
        if (action == "track") w.selectTrackMode(1);
        if (action == "mode") w.selectMode(1);
        if (action == "song") table(w)->setCurrentCell(0, 0);
        if (action == "empty row") table(w)->setCurrentCell(table(w)->rowCount() - 1, 0);
        QVERIFY(sounding(w.manager.midiout->sent).empty());
    }

    void U9_noStuckNotesWhenLooping()
    {
        GameManager m;
        load(m, midi({{0, 2, 19, 60}, {0, 19, 20, 62}}));
        m.options.timeB4Restart = 1;
        m.isIntervalOn = true;
        m.intInitTime = 1;
        m.intFinalTime = 3;
        m.songTime = 0.5;
        while (m.songTime < 3.4) play(m, 0.004);
        play(m, 0.3);
        QVERIFY(m.songTime < 1.5); // looped
        QVERIFY(sounding(m.midiout->sent).empty());
    }

    void U9_pedalIsReleasedOnPause()
    {
        Symphonium w;
        open(w, midi({{0, 1, 2, 60}, {0, 9, 10, 60}}, 1, [](smf::MidiFile &f) { f.addController(0, 500, 5, 64, 127); }));
        w.manager.songTime = 0;
        w.manager.isMIDIPlaying = true;
        play(w.manager, 3);
        w.on_actionPlay_Pause_triggered();
        QVERIFY(w.manager.midiout->sent.back() == MidiMsg({0xB5, 64, 0}));
    }

    void U9_stopReachesEveryChannel()
    {
        GameManager m;
        m.createRTMIDIobjects();
        m.sendStopMessage();
        std::set<int> channels;
        for (const MidiMsg &msg : m.midiout->sent) if ((msg[0] & 0xf0) == 0xb0 && msg[1] == 123) channels.insert(msg[0] & 0x0f);
        QCOMPARE(channels.size(), size_t(16));
    }

    // ---- Library and toolbar ----

    void U10_emptyRowStopsTheSong()
    {
        Symphonium w;
        open(w, midi({{0, 1, 9, 60}}));
        w.on_actionPlay_Pause_triggered();
        QVERIFY(w.manager.isMIDIPlaying);
        table(w)->setCurrentCell(table(w)->rowCount() - 1, 0);
        QVERIFY(!w.manager.isMIDIPlaying);
    }

    void U12_accentsInPath()
    {
        const QString path = midi({{0, 1, 2, 60}}, 1, {}, QString::fromUtf8("Prélude n°1 – été 春.mid"));
        Symphonium w;
        open(w, path);
        QCOMPARE(w.manager.songDuration, 2.0);
        QCOMPARE(dialogs, QStringList());
    }

    void U15_intervalBounds_data()
    {
        QTest::addColumn<double>("duration");
        QTest::newRow("whole minute") << 120.0;
        QTest::newRow("59 s") << 119.0;
        QTest::newRow("fraction") << 65.8;
        QTest::newRow("under 1 s") << 0.4;
        QTest::newRow("1 s") << 1.0;
    }
    void U15_intervalBounds()
    {
        QFETCH(double, duration);
        Symphonium w;
        open(w, midi({{0, 0, duration, 60}}));
        QVERIFY(w.manager.intFinalTime >= duration); // the default interval is the whole song
        QVERIFY(w.manager.intFinalTime < duration + 1);
        QCOMPARE(w.manager.intInitTime, 0.0);
        if (duration < 62) return;

        w.intervalBeginTime->setTime(QTime(0, 0, 59)); // the end must be at least 1:00
        QCOMPARE(w.manager.intInitTime, 59.0);
        QCOMPARE(w.intervalEndTime->minimumTime(), QTime(0, 1, 0));
        w.intervalEndTime->setTime(QTime(0, 1, 0)); // the beginning must be at most 0:59
        QCOMPARE(w.manager.intFinalTime, 60.0);
        QCOMPARE(w.intervalBeginTime->maximumTime(), QTime(0, 0, 59));
    }

    // ---- MIDI devices ----

    void U6_deviceReady_data()
    {
        QTest::addColumn<bool>("in");
        QTest::addColumn<bool>("out");
        QTest::addColumn<bool>("ready");
        QTest::newRow("both") << true << true << true;
        QTest::newRow("output only") << false << true << true; // can listen
        QTest::newRow("none") << false << false << false;
    }
    void U6_deviceReady()
    {
        QFETCH(bool, in);
        QFETCH(bool, out);
        QFETCH(bool, ready);
        if (!in) RtMidiIn::ports.clear();
        if (!out) RtMidiOut::ports.clear();
        Symphonium w;
        QCOMPARE(w.manager.isMIDIDeviceReady, ready); // default ports, at launch
        w.on_actionselect_MIDI_device_triggered();
        w.finishMIDIdeviceSelection();
        QCOMPARE(w.manager.isMIDIDeviceReady, ready); // ports chosen in the dialog
        for (const QString &text : dialogs) QVERIFY2(!text.contains("/issue\""), "dead link");
    }

    void U7_savedAlsaPortWithAnotherNumber()
    {
        RtMidiIn::ports = {"Midi Through:Midi Through Port-0 14:0", "Piano:Piano MIDI 1 28:0"};
        RtMidiOut::ports = {"Midi Through:Midi Through Port-0 14:0", "FLUID Synth (812):port 130:0"};
        GameManager m;
        m.createRTMIDIobjects();
        m.options.MIDIinPortName = "Piano:Piano MIDI 1 20:0";
        m.options.MIDIoutPortName = "FLUID Synth (812):port 128:0";
        m.connectRTMIDIatStart();
        QVERIFY(m.isMIDIDeviceReady);
        QCOMPARE(m.midiin->openedPort, 1);
        QCOMPARE(m.midiout->openedPort, 1);
        QVERIFY(!m.options.isConfigModified); // same devices: nothing to ask when closing
    }

    void U7_twoIdenticalDevices()
    {
        RtMidiIn::ports = {"Piano:Piano MIDI 1 20:0", "Piano:Piano MIDI 1 24:0"};
        GameManager m;
        m.createRTMIDIobjects();
        m.options.MIDIinPortName = "Piano:Piano MIDI 1 24:0";
        m.options.MIDIoutPortName = "Synth";
        m.connectRTMIDIatStart();
        QCOMPARE(m.midiin->openedPort, 1);
    }

    // ---- Settings ----

    void U11_settingsDoNotDependOnTheCurrentFolder()
    {
        GameOptions saved;
        saved.timeB4Restart = 12;
        QVERIFY(saved.saveConfig());
        QVERIFY(!QFile::exists("settings.ini"));
        QDir().mkdir("elsewhere");
        QVERIFY(QDir::setCurrent("elsewhere"));
        GameOptions loaded;
        loaded.loadConfig();
        QCOMPARE(loaded.timeB4Restart, 12.0);
    }

    void U11_oldSettingsAreImported()
    {
        {
            QSettings old("settings.ini", QSettings::IniFormat);
            old.setValue("timeB4Restart", 7.5);
            old.setValue("MIDIinPortName", "My piano");
        }
        GameOptions first;
        first.loadConfig();
        QCOMPARE(first.timeB4Restart, 7.5);
        QVERIFY(QFile::exists("settings.ini")); // the original is kept
        first.timeB4Restart = 3;
        QVERIFY(first.saveConfig());
        GameOptions second;
        second.loadConfig();
        QCOMPARE(second.timeB4Restart, 3.0); // not imported twice
        QCOMPARE(second.MIDIinPortName, QString("My piano"));
    }

    void U11_colorsKeepTheirTransparency()
    {
        GameOptions saved;
        saved.backgroundColor = QColor(1, 2, 3, 100);
        saved.keyboardNoteColor = QColor(4, 5, 6, 110);
        saved.MIDINoteColors[2] = QColor(7, 8, 9, 120);
        saved.saveConfig();
        GameOptions loaded;
        loaded.loadConfig();
        QCOMPARE(loaded.backgroundColor, QColor(1, 2, 3, 100));
        QCOMPARE(loaded.keyboardNoteColor, QColor(4, 5, 6, 110));
        QCOMPARE(loaded.MIDINoteColors[2], QColor(7, 8, 9, 120));
    }

    void U11_saveFailureIsReported()
    {
        const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
        QVERIFY(QDir().mkpath(config));
        QFile blocker(config + "/symphonium"); // a file where the folder should be
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        GameOptions options;
        const bool saved = options.saveConfig();
        blocker.remove();
        QVERIFY(!saved);
    }
};

QTEST_MAIN(Tests)
#include "tests.moc"
