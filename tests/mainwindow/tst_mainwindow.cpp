// The main window, used like a user does: library, buttons, slider and dialogs
#include "testsupport.h"

#include <QAbstractItemView>
#include <QAction>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QMessageBox>
#include <QPushButton>
#include <QShortcut>
#include <QSlider>
#include <QSpinBox>
#include <QTimeEdit>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVariantAnimation>
#include <QWheelEvent>

#include "librarypanel.h"
#include "symphonium.h"
#include "theme.h"
#include "widgets.h"

class TestMainWindow : public QObject
{
    Q_OBJECT

    QScopedPointer<Sandbox> sandbox;
    QScopedPointer<Symphonium> window;
    QTimer dialogCloser;
    QStringList dialogs; // texts of the message boxes that were opened

    QString song(const QList<Note> &notes, int tracks = 1, std::function<void(smf::MidiFile &)> extra = {}, const QString &name = "song.mid")
    {
        return writeMidi(sandbox->path(name), notes, tracks, extra);
    }
    // Launch the application with these files in the library, and select the first one
    void launch(const QStringList &files = {})
    {
        GameOptions options;
        options.timeB4Restart = 0; // songs start immediately
        options.MIDIinPortName = "Keyboard";
        options.MIDIoutPortName = "Synth";
        for (const QString &file : files) options.fileLibrary << file;
        QVERIFY(options.saveConfig());
        window.reset(new Symphonium);
        if (!files.isEmpty()) selectSong(LibraryPanel::songTitle(files[0]));
    }

    void relaunch()
    {
        window->close(); // saves the settings
        window.reset(); // before creating the other one: there is only one fake MIDI port
        window.reset(new Symphonium);
    }

    template <class T> T *child(const char *name)
    {
        T *widget = window->findChild<T *>(name);
        if (!widget) qFatal("%s not found", name);
        return widget;
    }
    void trigger(const char *action) { child<QAction>(action)->trigger(); }
    QSlider *slider() { return child<QSlider>("slider"); }
    QTreeWidget *library() { return child<QTreeWidget>("library"); }
    QStringList songs(bool visibleOnly = false) // "group/title"
    {
        QStringList names;
        for (int i = 0; i < library()->topLevelItemCount(); i++)
            for (int j = 0; j < library()->topLevelItem(i)->childCount(); j++)
                if (!visibleOnly || !library()->topLevelItem(i)->child(j)->isHidden())
                    names << library()->topLevelItem(i)->text(0) + "/" + library()->topLevelItem(i)->child(j)->text(0);
        return names;
    }
    void selectSong(const QString &title) // the library is sorted
    {
        const QList<QTreeWidgetItem *> found = library()->findItems(title, Qt::MatchExactly | Qt::MatchRecursive);
        QCOMPARE(found.size(), 1);
        library()->setCurrentItem(found[0]);
    }
    void removeSelectedSong()
    {
        for (QShortcut *shortcut : library()->findChildren<QShortcut *>()) if (shortcut->key() == QKeySequence(QKeySequence::Delete)) emit shortcut->activated();
    }
    void chooseMode(const QString &name)
    {
        for (QPushButton *button : window->findChildren<QPushButton *>()) if (button->text() == name) { button->click(); return; }
        QFAIL("mode not found");
    }
    void chooseTrack(int index)
    {
        QComboBox *tracks = child<QComboBox>("tracks");
        tracks->setCurrentIndex(index);
        emit tracks->activated(index);
    }
    void transpose(int semitones) { child<QSpinBox>("transpose")->setValue(semitones); }
    QStringList messages() { return window->findChild<MessageBar *>()->messages(); }
    void refresh() { QVERIFY(QMetaObject::invokeMethod(window.data(), "update", Qt::DirectConnection)); }
    void waitForTheEngine() { static_cast<MidiEngine *>(RtMidiIn::instance->callbackData)->sync([]() {}); } // everything that came before is done
    void receive(const MidiMsg &message) { RtMidiIn::instance->receive(message); waitForTheEngine(); refresh(); }
    void pressKey(int note, int velocity = 80) { receive({144, (unsigned char)note, (unsigned char)velocity}); }
    void releaseKey(int note) { receive({128, (unsigned char)note, 0}); }
    template <class T> T *dialogChild() // in the dialogs opened by the menus
    {
        for (QWidget *widget : QApplication::topLevelWidgets())
            if (widget->isVisible() && widget != window.data()) if (T *child = widget->findChild<T *>()) return child;
        qFatal("no such widget in the dialogs");
        return nullptr;
    }
    static std::function<bool(const QColor &)> like(QColor track) // the keys are slightly transparent, over white
    {
        return [track](const QColor &c) { return std::abs(c.hsvHue() - track.hsvHue()) < 8 && c.hsvSaturation() > 60; };
    }
    void openColor(const QString &name)
    {
        trigger("actionColors");
        child<QPushButton>(qPrintable("color " + name))->click();
    }
    QColor background() { return child<DisplayArea>("displayArea")->grab().toImage().pixelColor(50, 50); }
    bool isAKeyColored(std::function<bool(const QColor &)> expected)
    {
        const QImage image = child<DisplayArea>("displayArea")->grab().toImage();
        int count = 0;
        for (int y = image.height() * 0.9; y < image.height(); y++)
            for (int x = 0; x < image.width(); x++) if (x > 1 && x < image.width() - 2 && expected(image.pixelColor(x, y)) && expected(image.pixelColor(x - 2, y)) && expected(image.pixelColor(x + 2, y))) count++; // not the space between two keys
        return count > 20;
    }
    static bool isGray(const QColor &c) { return c.red() > 90 && c.red() < 200 && std::abs(c.red() - c.blue()) < 10 && std::abs(c.red() - c.green()) < 10; }
    int displayedMeasures() // horizontal lines on the right of the display, where there is no note
    {
        const QImage image = child<DisplayArea>("displayArea")->grab().toImage();
        const int x = image.width() - 3;
        const QRgb background = image.pixel(x, 1);
        int lines = 0;
        for (int y = 2; y < image.height() * 0.7; y++) if (image.pixel(x, y) != background && image.pixel(x, y - 1) == background) lines++;
        return lines;
    }
    bool isAKeyRed(double height = 0.9) // look at the piano from this height (0 = top of the display) to the bottom
    {
        const QImage image = child<DisplayArea>("displayArea")->grab().toImage();
        int red = 0;
        for (int y = image.height() * height; y < image.height(); y++)
            for (int x = 0; x < image.width(); x++)
            {
                const QColor c = image.pixelColor(x, y);
                if (c.red() > 180 && c.green() < 90 && c.blue() < 90) red++;
            }
        return red > 20;
    }
    static int count(const MidiMsg &message) { const auto messages = sent(); return std::count(messages.begin(), messages.end(), message); }
    static std::vector<MidiMsg> sent() { return RtMidiOut::sent(); }

private slots:
    void initTestCase()
    {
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
        sandbox.reset(new Sandbox);
        dialogs.clear();
    }
    void cleanup()
    {
        for (QWidget *widget : QApplication::topLevelWidgets()) if (widget != window.data()) widget->hide();
        window.reset();
        sandbox.reset();
    }

    // ---- Opening and displaying files ----

    void fileWithoutNotesIsDisplayed()
    {
        launch({song({})});
        refresh();
        QVERIFY(!window->grab().isNull());
    }

    void fileWithMoreTracksThanColorsIsDisplayed()
    {
        QList<Note> notes;
        for (int t = 0; t < 20; t++) notes << Note{t, 0, 2, 40 + t};
        launch({song(notes, 20)});
        refresh();
        QVERIFY(!window->grab().isNull());
    }

    void fileWithAccentsInItsPathIsPlayed()
    {
        launch({song({{0, 0.05, 1, 60}}, 1, {}, QString::fromUtf8("Prélude n°1 – été 春.mid"))});
        trigger("actionPlay_Pause");
        QTRY_COMPARE(notesOn(sent()).count(60), size_t(1));
        QCOMPARE(dialogs, QStringList());
    }

    // ---- Playing ----

    void sliderDoesNotReplayNotes()
    {
        QList<Note> notes;
        for (int i = 0; i < 100; i++) notes << Note{0, 0.1 + i * 0.02, 0.11 + i * 0.02, 20 + i};
        notes << Note{0, 99, 100, 10}; // long song = big slider steps
        launch({song(notes)});
        trigger("actionPlay_Pause");
        QTRY_COMPARE(notesOn(sent()).size(), size_t(100));
        for (const auto &count : notesOn(sent())) QCOMPARE(count.second, 1);
    }

    void pausedPositionDoesNotDrift()
    {
        launch({song({{0, 1, 61.3, 60}})});
        for (int position = 1; position <= 1000; position += 7)
        {
            slider()->setValue(position);
            for (int i = 0; i < 10; i++) refresh();
            QCOMPARE(slider()->value(), position);
        }
    }

    void noNoteIsStuckAfter_data()
    {
        QTest::addColumn<QString>("action");
        for (const char *action : {"pause", "stop", "forward", "back", "slider", "transpose", "track", "mode", "other song", "song removed"})
            QTest::newRow(action) << QString(action);
    }
    void noNoteIsStuckAfter()
    {
        QFETCH(QString, action);
        launch({song({{0, 0.01, 9, 60}, {0, 0.01, 9, 64}, {0, 9, 20, 65}}), song({{0, 5, 6, 70}}, 1, {}, "other.mid")});
        trigger("actionPlay_Pause");
        QTRY_COMPARE(sounding(sent()).size(), size_t(2));

        const size_t before = sent().size();
        if (action == "pause") trigger("actionPlay_Pause");
        if (action == "stop") trigger("actionStop");
        if (action == "forward") trigger("actionSkip_Fwd");
        if (action == "back") trigger("actionSkip_Back");
        if (action == "slider") slider()->setValue(900);
        if (action == "transpose") transpose(3);
        if (action == "track") chooseTrack(1);
        if (action == "mode") chooseMode("Learn");
        if (action == "other song") selectSong("other");
        if (action == "song removed") removeSelectedSong();
        const auto released = [&](int note) { // the song may already play it again
            const std::vector<MidiMsg> messages = sent();
            return std::any_of(messages.begin() + before, messages.end(), [note](const MidiMsg &m) { return isNoteOff(m) && m[1] == note; });
        };
        QTRY_VERIFY(released(60) && released(64));
    }

    void noNoteIsStuckAfterClosing()
    {
        launch({song({{0, 0.01, 9, 60}})});
        trigger("actionPreferences");
        child<QCheckBox>("forwardKeyboard")->setChecked(true);
        refresh();
        pressKey(70);
        trigger("actionPlay_Pause");
        QTRY_COMPARE(sounding(sent()), std::set<int>({60, 70}));
        window.reset();
        QVERIFY(sounding(sent()).empty());
    }

    void pedalIsReleasedOnPause()
    {
        const MidiMsg pedalDown = {0xB5, 64, 127}, pedalUp = {0xB5, 64, 0};
        launch({song({{0, 9, 10, 60}}, 1, [](smf::MidiFile &f) { f.addController(0, 10, 5, 64, 127); })});
        trigger("actionPlay_Pause");
        QTRY_VERIFY(count(pedalDown) == 1);
        trigger("actionPlay_Pause");
        QTRY_VERIFY(sent().back() == pedalUp);
    }

    void removingTheSongStopsIt()
    {
        QList<Note> notes;
        for (int i = 0; i < 500; i++) notes << Note{0, i * 0.01, i * 0.01 + 0.005, 60};
        launch({song(notes)});
        trigger("actionPlay_Pause");
        QTRY_VERIFY(notesOn(sent())[60] > 3);
        removeSelectedSong();
        waitForTheEngine();
        const int count = notesOn(sent())[60];
        QTest::qWait(150);
        QCOMPARE(notesOn(sent())[60], count);
    }

    // ---- Learn mode ----

    void wrongNotesAreRed_data()
    {
        QTest::addColumn<int>("note");
        QTest::addColumn<double>("height"); // the black keys are shorter
        QTest::addColumn<bool>("red");
        QTest::newRow("right") << 60 << 0.9 << false;
        QTest::newRow("white key") << 62 << 0.9 << true;
        QTest::newRow("black key") << 61 << 0.8 << true;
        QTest::newRow("left of the displayed keys") << 30 << 0.9 << true;
        QTest::newRow("right of the displayed keys") << 100 << 0.9 << true;
    }
    void wrongNotesAreRed()
    {
        QFETCH(int, note);
        QFETCH(double, height);
        QFETCH(bool, red);
        launch({song({{0, 3, 3.5, 60}, {0, 9, 10, 55}, {0, 9, 10, 72}})});
        chooseMode("Learn");
        trigger("actionPlay_Pause");
        refresh();
        QVERIFY(!isAKeyRed(height));
        pressKey(note);
        QCOMPARE(isAKeyRed(height), red);
        releaseKey(note);
        QVERIFY(!isAKeyRed(height));
    }

    void noKeyIsRedOutsideOfTheLearnMode()
    {
        launch({song({{0, 1, 2, 60}, {0, 1, 2, 72}})});
        pressKey(62); // not playing
        QVERIFY(!isAKeyRed());
        releaseKey(62);
        trigger("actionPlay_Pause"); // listen
        pressKey(62);
        QVERIFY(!isAKeyRed());
    }

    // ---- Play mode ----

    void onlyThePlayerLightsTheKeysOfTheActiveTracks()
    {
        const GameOptions options;
        launch({song({{0, 0, 5, 60}, {1, 0, 5, 72}}, 2)});
        const auto active = like(options.MIDINoteColors[0]), other = like(options.MIDINoteColors[1]), player = like(options.keyboardNoteColor);
        trigger("actionPlay_Pause");
        QTRY_VERIFY(isAKeyColored(active)); // listen
        chooseMode("Play");
        refresh();
        QVERIFY(!isAKeyColored(active));
        QVERIFY(!isAKeyColored(other));

        chooseTrack(1); // the other one is the accompaniment
        refresh();
        QTRY_VERIFY(isAKeyColored(isGray));
        QVERIFY(!isAKeyColored(active));
        pressKey(60, 70); // not the velocity of the song: it would be taken for an echo of the device
        QVERIFY(isAKeyColored(player));
        releaseKey(60);
        QVERIFY(!isAKeyColored(player));
    }

    // ---- Tracks ----

    void tracksAreListedByName()
    {
        launch({song({{1, 0, 1, 60}, {3, 0, 1, 40}}, 4, [](smf::MidiFile &f) {
            f.addTrackName(0, 0, "Title of the song");
            f.addTrackName(1, 0, "Piano right");
        })});
        QStringList tracks;
        QComboBox *combo = child<QComboBox>("tracks");
        for (int i = 1; i < combo->count(); i++) tracks << combo->itemText(i);
        QCOMPARE(tracks, QStringList({"1: Piano right", "Track 3"})); // those without notes are hidden

        chooseTrack(2); // track 3
        trigger("actionPlay_Pause");
        QTRY_VERIFY(notesOn(sent()).count(40));
        QVERIFY(!notesOn(sent()).count(60));
    }

    void keysHaveTheColorOfTheirTrack()
    {
        launch({song({{0, 0, 5, 60}, {1, 0, 5, 72}}, 2)});
        trigger("actionPlay_Pause");
        const GameOptions options;
        QTRY_VERIFY(isAKeyColored(like(options.MIDINoteColors[0])));
        QVERIFY(isAKeyColored(like(options.MIDINoteColors[1])));
    }

    void keysOfInactiveTracksAreGray()
    {
        launch({song({{0, 0, 5, 60}, {1, 0, 5, 72}}, 2)});
        trigger("actionPlay_Pause");
        QTRY_VERIFY(isAKeyColored(like(GameOptions().MIDINoteColors[1])));
        QVERIFY(!isAKeyColored(isGray));
        chooseTrack(1);
        refresh();
        QTRY_VERIFY(isAKeyColored(isGray));
    }

    void activeTrackWinsWhenBothPlayTheSameKey()
    {
        launch({song({{0, 0, 5, 60}, {1, 0, 5, 60}}, 2)});
        trigger("actionPlay_Pause");
        QTest::qWait(50);
        for (int track : {1, 2})
        {
            chooseTrack(track);
            refresh();
            QVERIFY(!isAKeyColored(isGray));
        }
    }

    void veryShortNotesAreVisible()
    {
        launch({song({{0, 2, 2.001, 60}, {0, 9, 10, 72}})});
        refresh();
        const QColor color = GameOptions().MIDINoteColors[0];
        const QImage image = child<DisplayArea>("displayArea")->grab().toImage();
        int rows = 0;
        for (int y = 0; y < image.height() * 0.7; y++)
            for (int x = 0; x < image.width(); x++) if (image.pixelColor(x, y) == color) { rows++; break; }
        QVERIFY2(rows >= 4, qPrintable(QString::number(rows)));
    }

    // ---- Colors ----

    void colorDialogStartsFromTheCurrentColor()
    {
        launch();
        openColor("Background");
        QCOMPARE(dialogChild<QColorDialog>()->currentColor().rgb(), GameOptions().backgroundColor.rgb());
        QCOMPARE(background().rgb(), GameOptions().backgroundColor.rgb());
        dialogChild<QColorDialog>()->setCurrentColor(QColor(10, 60, 120));
        refresh();
        QCOMPARE(background(), QColor(10, 60, 120));
    }

    void eachInstrumentCanHaveItsOwnSound()
    {
        launch({song({}, 1, [](smf::MidiFile &f) {
            f.addNoteOn(0, 0, 3, 60, 80);
            f.addNoteOff(0, 20000, 3, 60);
        })});
        trigger("actionPlay_Pause");
        QTRY_COMPARE(sounding(RtMidiOut::sent()), std::set<int>({60})); // on the first channel
        trigger("actionPreferences");
        child<QCheckBox>("separateChannels")->setChecked(true);
        QTRY_VERIFY(sounding(RtMidiOut::sent()).empty()); // the note is not stuck on the previous channel
        slider()->setValue(0);
        trigger("actionStop");
        waitForTheEngine(); // the note may just have been played again
        trigger("actionPlay_Pause");
        QTRY_COMPARE(sounding(RtMidiOut::sent()), std::set<int>({3 * 128 + 60}));
        relaunch();
        trigger("actionPreferences");
        QVERIFY(child<QCheckBox>("separateChannels")->isChecked());
    }

    void keyboardIsHeardWithTheBuiltInSound()
    {
        launch({song({})});
        trigger("actionPreferences");
        QCheckBox *forward = child<QCheckBox>("forwardKeyboard");
        QSlider *volume = child<QSlider>("keyboardVolume");
        QVERIFY(!forward->isChecked() && !volume->isEnabled());
        QComboBox *outputs = child<QComboBox>("midiOutput");
        const auto choose = [&](int index) { outputs->setCurrentIndex(index); emit outputs->activated(index); };
        choose(1); // the built-in sound
        QVERIFY(forward->isChecked() && volume->isEnabled());
        volume->setValue(150);
        relaunch();
        trigger("actionPreferences");
        forward = child<QCheckBox>("forwardKeyboard");
        outputs = child<QComboBox>("midiOutput");
        QVERIFY(forward->isChecked());
        QCOMPARE(child<QSlider>("keyboardVolume")->value(), 150);
        forward->setChecked(false); // the choice of the user stays when another device does not change the sound
        choose(1);
        QVERIFY(!forward->isChecked());
        forward->setChecked(true);
        choose(outputs->count() - 1);
        QVERIFY(!forward->isChecked()); // a piano makes its own sound
    }

    void bassHasItsOwnSound()
    {
        launch({song({}, 1, [](smf::MidiFile &f) {
            f.addPatchChange(0, 0, 3, 33);
            f.addNoteOn(0, 0, 3, 40, 80);
            f.addNoteOff(0, 20000, 3, 40);
        })});
        trigger("actionPlay_Pause");
        QTRY_COMPARE(sounding(RtMidiOut::sent()), std::set<int>({40}));
        QComboBox *instrument = child<QComboBox>("instrument");
        instrument->setCurrentIndex(instrument->findData("bass4"));
        emit instrument->activated(instrument->currentIndex());
        QTRY_VERIFY(sounding(RtMidiOut::sent()).empty()); // the note is not stuck on the previous channel
        slider()->setValue(0);
        trigger("actionStop");
        waitForTheEngine(); // the note may just have been played again
        trigger("actionPlay_Pause");
        QTRY_COMPARE(sounding(RtMidiOut::sent()), std::set<int>({3 * 128 + 40}));
        trigger("actionPreferences");
        QVERIFY(child<QCheckBox>("separateChannels")->isChecked());
        instrument->setCurrentIndex(instrument->findData("piano"));
        emit instrument->activated(instrument->currentIndex());
        QVERIFY(!child<QCheckBox>("separateChannels")->isChecked()); // the window is still open
    }

    void wheelScrollsThePreferencesWithoutChangingThem()
    {
        launch();
        window->show();
        trigger("actionPreferences");
        for (const char *name : {"midiInput", "midiOutput", "language"})
        {
            QComboBox *combo = child<QComboBox>(name);
            combo->setCurrentIndex(0);
            QSignalSpy chosen(combo, &QComboBox::activated);
            const QPointF center = combo->rect().center();
            QWheelEvent wheel(center, combo->mapToGlobal(center), QPoint(), QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(combo, &wheel);
            QCOMPARE(combo->currentIndex(), 0);
            QCOMPARE(chosen.count(), 0);
            QVERIFY(!wheel.isAccepted()); // left to the page, that scrolls
        }
    }

    void backgroundIsNeverTransparent()
    {
        launch();
        openColor("Background");
        dialogChild<QColorDialog>()->setCurrentColor(QColor(10, 60, 120, 30));
        refresh();
        QCOMPARE(background(), QColor(10, 60, 120));
    }

    void pressedKeysCanHaveTheColorOfTheTrack()
    {
        const GameOptions options;
        launch({song({{0, 3, 4, 60}, {1, 3, 4, 72}}, 2)});
        pressKey(72);
        QVERIFY(isAKeyColored(like(options.keyboardNoteColor)));

        trigger("actionColors");
        child<QCheckBox>("useTrackColor")->setChecked(true);
        refresh();
        QVERIFY(!isAKeyColored(like(options.keyboardNoteColor)));
        QVERIFY(isAKeyColored(like(options.MIDINoteColors[1]))); // the track that has this note

        chooseTrack(1);
        refresh();
        QVERIFY(isAKeyColored(like(options.MIDINoteColors[0]))); // the track being played
    }

    // ---- Measures ----

    void trackOfTheInstrumentIsSelected()
    {
        launch({song({{1, 0, 1, 60}, {2, 0, 1, 30}}, 3, [](smf::MidiFile &f) { f.addPatchChange(1, 0, 0, 0); f.addPatchChange(2, 0, 0, 33); })});
        QComboBox *tracks = child<QComboBox>("tracks"), *instrument = child<QComboBox>("instrument");
        QCOMPARE(tracks->currentData().toInt(), 0);
        const auto choose = [&](const QString &id) { instrument->setCurrentIndex(instrument->findData(id)); emit instrument->activated(instrument->currentIndex()); };
        choose("bass4");
        QCOMPARE(tracks->currentData().toInt(), 3); // all of them, then the tracks from 1
        choose("guitar"); // no such track
        QCOMPARE(tracks->currentData().toInt(), 0);
        choose("bass4");
        choose("piano");
        QCOMPARE(tracks->currentData().toInt(), 0);
    }

    void measuresCanBeHidden()
    {
        QList<Note> notes;
        for (int i = 0; i < 20; i++) notes << Note{0, double(i), i + 0.5, 60};
        launch({song(notes, 1, [](smf::MidiFile &f) { f.addTimeSignature(0, 0, 2, 4); })});
        refresh();
        QVERIFY(displayedMeasures() >= 2); // one every 2 s, 5 s displayed
        trigger("actionShow_Measures");
        refresh();
        QCOMPARE(displayedMeasures(), 0);
    }

    // ---- Interval ----

    void intervalBounds_data()
    {
        QTest::addColumn<double>("duration");
        QTest::addColumn<QTime>("end"); // rounded up, so that the whole song is played
        QTest::newRow("whole minutes") << 120.0 << QTime(0, 2, 0);
        QTest::newRow("one second less") << 119.0 << QTime(0, 1, 59);
        QTest::newRow("fraction") << 65.8 << QTime(0, 1, 6);
        QTest::newRow("under 1 s") << 0.4 << QTime(0, 0, 1);
        QTest::newRow("1 s") << 1.0 << QTime(0, 0, 1);
    }
    void intervalBounds()
    {
        QFETCH(double, duration);
        QFETCH(QTime, end);
        launch({song({{0, 0, duration, 60}})});
        QTimeEdit *from = child<QTimeEdit>("loopBegin"), *to = child<QTimeEdit>("loopEnd");
        QCOMPARE(from->time(), QTime(0, 0, 0));
        QCOMPARE(to->time(), end);
        if (duration < 62) return;

        from->setTime(QTime(0, 0, 59));
        QCOMPARE(to->minimumTime(), QTime(0, 1, 0));
        to->setTime(QTime(0, 1, 0));
        QCOMPARE(from->maximumTime(), QTime(0, 0, 59));
    }

    // ---- MIDI devices ----

    void modesThatNeedADevice_data()
    {
        QTest::addColumn<bool>("in");
        QTest::addColumn<bool>("out");
        QTest::addColumn<bool>("throughDialog");
        QTest::addColumn<bool>("available");
        for (bool dialog : {false, true})
        {
            const char *when = dialog ? "chosen" : "at launch";
            QTest::addRow("both, %s", when) << true << true << dialog << true;
            QTest::addRow("output only, %s", when) << false << true << dialog << false; // the sound comes out, but there is nothing to play with
            QTest::addRow("none, %s", when) << false << false << dialog << false;
        }
    }
    void modesThatNeedADevice()
    {
        QFETCH(bool, in);
        QFETCH(bool, out);
        QFETCH(bool, throughDialog);
        QFETCH(bool, available);
        if (!in) RtMidiIn::ports.clear();
        if (!out) RtMidiOut::ports.clear();
        window.reset(new Symphonium); // nothing saved: default ports
        if (throughDialog)
        {
            trigger("actionselect_MIDI_device");
            for (const char *name : {"midiInput", "midiOutput"})
            {
                QComboBox *combo = child<QComboBox>(name);
                combo->setCurrentIndex(combo->count() - 1); // the only device, or "None"
                emit combo->activated(combo->currentIndex());
            }
        }
        QCOMPARE(dialogs, QStringList()); // nothing to close
        window->findChild<MessageBar *>()->clear();
        chooseMode("Learn");
        QCOMPARE(messages().isEmpty(), available); // otherwise a message asks for a device
    }

    void refusedActionIsShownEachTimeThenItsMessageLeaves()
    {
        RtMidiIn::ports.clear();
        launch({song({{0, 0, 1, 60}})});
        window->findChild<MessageBar *>()->clear();
        window->show();
        window->activateWindow();
        QTRY_VERIFY(window->isActiveWindow());
        chooseMode("Play");
        QCOMPARE(messages().size(), 1);
        QFrame *row = window->findChild<QFrame *>("message");
        QTimer *timer = row->findChild<QTimer *>();
        QVERIFY(timer && timer->isActive());
        QVERIFY(!row->findChild<QVariantAnimation *>()); // just appeared

        QTest::qWait(1000); // Qt may move such a timer by 5%
        const int before = timer->remainingTime();
        chooseMode("Play"); // again, while the message is displayed
        QCOMPARE(messages().size(), 1);
        QVERIFY(timer->remainingTime() > before);
        QVariantAnimation *highlight = row->findChild<QVariantAnimation *>();
        QVERIFY(highlight && highlight->state() == QAbstractAnimation::Running);

        timer->start(1);
        QTRY_COMPARE(messages(), QStringList());
        QVERIFY(!window->findChild<MessageBar *>()->isVisible());
    }

    void lastingMessageStays()
    {
        launch();
        MessageBar *bar = window->findChild<MessageBar *>();
        bar->clear();
        bar->add("Important", QString(), {}, true);
        QVERIFY(!window->findChild<QFrame *>("message")->findChild<QTimer *>());
        bar->remove("Important");
        QCOMPARE(messages(), QStringList());
    }

    void savedDeviceIsNotForgottenWhenItIsUnplugged()
    {
        launch();
        window.reset();
        RtMidiIn::ports = RtMidiOut::ports = {"Other"};
        window.reset(new Symphonium);
        QCOMPARE(RtMidiOut::instance.load()->openedPort.load(), 0);
        QCOMPARE(messages().size(), 1);
        window->close(); // saves the settings
        window.reset();
        GameOptions options;
        options.loadConfig();
        QCOMPARE(options.MIDIinPortName, QString("Keyboard"));
        QCOMPARE(options.MIDIoutPortName, QString("Synth"));
    }

    // ---- Library ----

    void songsAreGroupedByFolderAndSorted()
    {
        QDir(sandbox->path("")).mkdir("B folder");
        QDir(sandbox->path("")).mkdir("A folder");
        for (const char *name : {"B folder/Chopin - Waltz.mid", "B folder/Bach - Minuet.mid", "A folder/No composer.mid", "Alone.mid"})
            song({{0, 0, 1, 60}}, 1, {}, name);
        GameOptions options;
        options.dirLibrary << QDir(sandbox->path("B folder")) << QDir(sandbox->path("A folder"));
        options.fileLibrary << sandbox->path("Alone.mid") << sandbox->path("B folder/Bach - Minuet.mid"); // the last one twice
        QVERIFY(options.saveConfig());
        window.reset(new Symphonium);
        QCOMPARE(songs(), QStringList({"A folder/No composer", "B folder/Minuet", "B folder/Waltz", "My files/Alone"}));

        QLineEdit *search = window->findChild<LibraryPanel *>()->findChild<QLineEdit *>();
        search->setText("chop");
        QCOMPARE(songs(true), QStringList({"B folder/Waltz"}));
        search->clear();
        QCOMPARE(songs(true).size(), 4);
    }

    void removedSongStaysRemovedUntilItIsAddedAgain()
    {
        QDir(sandbox->path("")).mkdir("folder");
        const QString a = song({{0, 0, 1, 60}}, 1, {}, "folder/a.mid");
        song({{0, 0, 1, 60}}, 1, {}, "folder/b.mid");
        GameOptions options;
        options.dirLibrary << QDir(sandbox->path("folder"));
        QVERIFY(options.saveConfig());
        window.reset(new Symphonium);
        selectSong("a");
        removeSelectedSong();
        QCOMPARE(songs(), QStringList({"folder/b"}));
        QVERIFY(QFile::exists(a));
        relaunch();
        QCOMPARE(songs(), QStringList({"folder/b"}));
        window->findChild<LibraryPanel *>()->addFiles({a, a});
        QCOMPARE(songs(), QStringList({"folder/a", "folder/b"}));
    }

    void removalCanBeUndoneAndIsSaved()
    {
        launch({song({{0, 0, 1, 60}})});
        removeSelectedSong();
        QCOMPARE(songs(), QStringList());
        QCOMPARE(messages().size(), 1);
        for (QPushButton *button : window->findChildren<QPushButton *>()) if (button->text() == "Undo") { button->click(); break; }
        QCOMPARE(songs(), QStringList({"My files/song"}));
        QCOMPARE(messages(), QStringList());

        selectSong("song");
        removeSelectedSong();
        relaunch();
        QCOMPARE(songs(), QStringList()); // the last song of the list too
    }

    void invalidFilesAndFoldersAreReportedWithoutBlocking()
    {
        QFile file(sandbox->path("text.mid"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("not MIDI");
        file.close();
        GameOptions options;
        options.fileLibrary << file.fileName();
        options.dirLibrary << QDir(sandbox->path("missing"));
        QVERIFY(options.saveConfig());
        window.reset(new Symphonium);
        QCOMPARE(messages().size(), 2);
        window->findChild<LibraryPanel *>()->addFiles({file.fileName()});
        QCOMPARE(messages().size(), 3);
        trigger("actionPlay_Pause"); // no song
        QCOMPARE(messages().size(), 4);
        QCOMPARE(dialogs, QStringList());
    }

    // ---- Values typed with the keyboard, shortcuts ----

    void valuesCanBeTyped()
    {
        launch();
        window->show();
        QVERIFY(QTest::qWaitForWindowActive(window.data()));
        QSpinBox *speed = child<QSpinBox>("speed");
        QLineEdit *edit = speed->findChild<QLineEdit *>();
        QTest::mouseClick(edit, Qt::LeftButton);
        QTest::qWait(20);
        QTest::keyClicks(edit, "75");
        QCOMPARE(speed->value(), 100); // not before Enter
        QTest::keyClick(speed, Qt::Key_Return);
        QCOMPARE(speed->value(), 75);
        QVERIFY(!speed->hasFocus());

        QTest::mouseClick(edit, Qt::LeftButton);
        QTest::qWait(20);
        QTest::keyClicks(edit, "20");
        QTest::keyClick(speed, Qt::Key_Escape);
        QCOMPARE(speed->value(), 75);
        QCOMPARE(edit->text(), QString("Speed 75%"));

        QTest::mouseDClick(edit, Qt::LeftButton);
        QCOMPARE(speed->value(), 100);

        QSpinBox *volume = child<QSpinBox>("volume");
        volume->setValue(450);
        QCOMPARE(child<QSlider>("volumeSlider")->value(), 200);
        QCOMPARE(volume->value(), 450);
    }

    void volumeSliderDoesNotFloodTheDevice()
    {
        launch({song({{0, 5, 9, 60}})});
        QSlider *volume = child<QSlider>("volumeSlider");
        waitForTheEngine(); // the messages of the new song
        const size_t before = sent().size();
        QElapsedTimer timer;
        timer.start();
        for (int value = 100; value >= 20; value--) // dragged quickly
        {
            volume->setValue(value);
            refresh();
        }
        QVERIFY(sent().size() - before <= size_t(timer.elapsed() / 4 + 2)); // the notes have to go through the same cable
        std::map<int, int> expected;
        for (int channel = 0; channel < 16; channel++) expected[channel] = 64 * 20 / 100;
        const auto last = []() {
            std::map<int, int> volumes; // of each channel
            for (const MidiMsg &m : sent()) if ((m[0] & 0xf0) == 0xb0 && m[1] == 7) volumes[m[0] & 0x0f] = m[2];
            return volumes;
        };
        QTRY_COMPARE(last(), expected);
        const size_t after = sent().size();
        QTest::qWait(50);
        QCOMPARE(sent().size(), after); // nothing left to say
    }

    void shortcutsDoNotDisturbTheSearch()
    {
        launch({song({{0, 0, 10, 60}})});
        window->show();
        QVERIFY(QTest::qWaitForWindowActive(window.data()));
        trigger("actionPlay_Pause");
        QLineEdit *search = window->findChild<LibraryPanel *>()->findChild<QLineEdit *>();
        search->setFocus();
        QTest::keyClicks(search, "s s");
        QCOMPARE(search->text(), QString("s s"));
        QCOMPARE(child<QAction>("actionPlay_Pause")->text(), QString("Play")); // not refreshed yet
        refresh();
        QCOMPARE(child<QAction>("actionPlay_Pause")->text(), QString("Pause")); // still playing
        search->clearFocus();
        QTest::keyClick(window.data(), Qt::Key_S);
        refresh();
        QCOMPARE(child<QAction>("actionPlay_Pause")->text(), QString("Play"));
    }

    // ---- Seek bar ----

    void clickOnTheSeekBarMovesTheSong()
    {
        launch({song({{0, 0, 100, 60}})});
        window->show();
        SeekBar *bar = window->findChild<SeekBar *>();
        QTest::mouseClick(bar, Qt::LeftButton, {}, QPoint(bar->width() / 2, bar->height() / 2));
        QVERIFY2(std::abs(bar->value() - 500) < 5, qPrintable(QString::number(bar->value())));
        refresh();
        QCOMPARE(child<QLabel>("time")->text(), QString("0:%1 / 1:40").arg(bar->value() / 10)); // 49 or 50: depends on the width, in pixels
    }

    void loopIsMovedWithTheMouse()
    {
        launch({song({{0, 0, 100, 60}})});
        window->resize(1200, 800);
        window->show();
        SeekBar *bar = window->findChild<SeekBar *>();
        QTimeEdit *from = child<QTimeEdit>("loopBegin"), *to = child<QTimeEdit>("loopEnd");
        QVERIFY(!from->isVisible());
        child<QPushButton>("loop")->click();
        QTest::qWait(20);
        QVERIFY(from->isVisible());
        auto x = [&](double ratio) { return QPoint(7 + ratio * (bar->width() - 14), bar->height() / 2); };
        auto drag = [&](double a, double b) {
            QTest::mousePress(bar, Qt::LeftButton, {}, x(a));
            QTest::mouseMove(bar, x(b));
            QTest::mouseRelease(bar, Qt::LeftButton, {}, x(b));
        };
        drag(1, 0.6);
        drag(0, 0.2);
        QVERIFY(std::abs(QTime(0, 0).secsTo(from->time()) - 20) <= 1);
        QVERIFY(std::abs(QTime(0, 0).secsTo(to->time()) - 60) <= 1);
        drag(0.2, 0.9); // the beginning stays before the end
        QCOMPARE(from->time().secsTo(to->time()), 1);
        drag(0.5, 0.4); // not a bound: the position
        QCOMPARE(from->time().secsTo(to->time()), 1);
        QVERIFY(std::abs(bar->value() - 400) < 10);
    }

    void metronomeNeedsMeasures()
    {
        QList<Note> quarters;
        for (int i = 0; i < 8; i++) quarters << Note{0, double(i), i + 0.5, 60};
        const QString with = song(quarters, 1, [](smf::MidiFile &f) { f.addTimeSignature(0, 0, 4, 4); }, "with.mid"), without = song(quarters, 1, {}, "without.mid");
        launch({with, without});
        QPushButton *button = child<QPushButton>("metronome");
        const QString tip = button->toolTip();
        QVERIFY(button->isEnabled());
        button->click();
        trigger("actionPlay_Pause");
        QTRY_VERIFY(notesOn(RtMidiOut::sent())[76] == 1); // the output is a device: with its percussion
        selectSong(LibraryPanel::songTitle(without));
        QVERIFY(!button->isEnabled());
        QVERIFY(button->toolTip() != tip);
        selectSong(LibraryPanel::songTitle(with)); // it is still on
        QVERIFY(button->isEnabled() && button->isChecked());

        const auto levels = [this]() { return child<QToolButton>("metronomeVolume")->menu()->actions(); };
        QCOMPARE(levels().size(), 3);
        QVERIFY(levels()[1]->isChecked());
        levels()[2]->trigger();
        relaunch(); // it is kept, but the metronome is off
        QVERIFY(levels()[2]->isChecked() && !levels()[1]->isChecked());
        QVERIFY(!child<QPushButton>("metronome")->isChecked());
    }

    // ---- Display ----

    void pianoFillsTheWidth()
    {
        launch({song({{0, 0, 5, 60}, {0, 0, 5, 83}})}); // from B3 to C6
        DisplayArea *area = child<DisplayArea>("displayArea");
        for (int i = 0; i < 4; i++)
        {
            window->resize(1100 + 7 * i, 700);
            refresh();
            const QImage image = area->grab().toImage();
            const int y = image.height() - 32;
            int keys = 0;
            bool inKey = false;
            for (int x = 0; x < image.width(); x++)
            {
                const QColor c = image.pixelColor(x, y);
                const bool isKey = c.lightness() > 200 || c.hsvSaturation() > 60; // white, or colored when played
                if (isKey && !inKey) keys++;
                inKey = isKey;
            }
            QCOMPARE(keys, 16); // all complete
            QVERIFY(image.pixelColor(image.width() - 3, y).lightness() > 200);
        }
    }

    // ---- Settings and full screen ----

    void settingsAreKeptWithoutAsking()
    {
        launch();
        child<QSpinBox>("volume")->setValue(150);
        transpose(-3);
        child<QDoubleSpinBox>("visibleTime")->setValue(8);
        trigger("actionShow_Octaves");
        relaunch();
        QCOMPARE(dialogs, QStringList());
        QCOMPARE(child<QSpinBox>("volume")->value(), 150);
        QCOMPARE(child<QSpinBox>("transpose")->value(), -3);
        QCOMPARE(child<QDoubleSpinBox>("visibleTime")->value(), 8.0);
        QVERIFY(!child<QAction>("actionShow_Octaves")->isChecked());
        const MidiMsg volume = {176, 7, 96}; // 64 * 150 %
        QTRY_VERIFY(count(volume) > 0); // applied, not only displayed
    }

    void eachSongHasItsOwnSpeed()
    {
        const QStringList files = {song({{0, 1, 2, 60}}, 1, {}, "slow.mid"), song({{0, 1, 2, 60}}, 1, {}, "other.mid")};
        launch(files);
        QSpinBox *speed = child<QSpinBox>("speed");
        speed->setValue(50);
        selectSong("other");
        QCOMPARE(speed->value(), 100);
        trigger("actionPlay_Pause");
        QElapsedTimer timer;
        timer.start();
        QTRY_VERIFY(notesOn(sent()).count(60));
        QVERIFY2(timer.elapsed() < 1500, "still played at the speed of the other song"); // 1 s, instead of 2
        selectSong("slow");
        QCOMPARE(speed->value(), 50);
        relaunch();
        selectSong("slow");
        QCOMPARE(child<QSpinBox>("speed")->value(), 100); // not an option that stays
    }

    void fullScreenOnlyKeepsThePlaybackBar()
    {
        launch();
        window->show();
        trigger("actionFull_Screen");
        QTRY_VERIFY(window->isFullScreen());
        QVERIFY(child<QFrame>("playBar")->isVisible());
        QVERIFY(!child<QFrame>("topBar")->isVisible());
        QVERIFY(!library()->isVisible());
        QVERIFY(QTest::qWaitForWindowActive(window.data()));
        QTest::keyClick(window.data(), Qt::Key_Escape);
        QTRY_VERIFY(!window->isFullScreen());
        QVERIFY(child<QFrame>("topBar")->isVisible());
        QVERIFY(library()->isVisible());
    }

    // ---- Theme (last: it stays applied) ----

    void itemUnderTheMouseIsReadableInTheLists()
    {
        Theme::apply(*qApp);
        launch({song({{0, 0, 1, 60}, {1, 0, 1, 72}}, 2)});
        window->show();
        trigger("actionselect_MIDI_device");
        for (const char *name : {"tracks", "midiInput", "midiOutput"})
        {
            QComboBox *combo = child<QComboBox>(name);
            combo->showPopup();
            QAbstractItemView *view = combo->view();
            view->setCurrentIndex(combo->model()->index(1, 0)); // what the mouse does
            const QImage image = view->viewport()->grab(view->visualRect(view->currentIndex())).toImage();
            int darkest = 255, lightest = 0;
            for (int y = 0; y < image.height(); y++)
                for (int x = image.width() / 8; x < image.width(); x++)
                {
                    darkest = std::min(darkest, qGray(image.pixel(x, y)));
                    lightest = std::max(lightest, qGray(image.pixel(x, y)));
                }
            QVERIFY2(lightest - darkest > 120, name);
            combo->hidePopup();
        }
    }
};

QTEST_MAIN(TestMainWindow)
#include "tst_mainwindow.moc"
