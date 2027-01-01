// The main window, used like a user does: library, buttons, slider and dialogs
#include "testsupport.h"

#include <QAction>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QMessageBox>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimeEdit>

#include "symphonium.h"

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
        if (!files.isEmpty()) selectRow(0);
    }

    template <class T> T *child(const char *name)
    {
        T *widget = window->findChild<T *>(name);
        if (!widget) qFatal("%s not found", name);
        return widget;
    }
    void trigger(const char *action) { child<QAction>(action)->trigger(); }
    QSlider *slider() { return child<QSlider>("slider"); }
    int emptyRow() { return child<QTableWidget>("libraryTableWidget")->rowCount() - 1; }
    void selectRow(int row) { child<QTableWidget>("libraryTableWidget")->setCurrentCell(row, 0); }
    void choose(const QString &firstItem, int index) // in the combo box that starts with this item
    {
        for (QComboBox *combo : window->findChildren<QComboBox *>())
            if (combo->itemText(0) == firstItem) { combo->setCurrentIndex(index); emit combo->activated(index); return; }
        QFAIL("combo box not found");
    }
    void transpose(int halftones)
    {
        for (QSpinBox *spin : window->findChildren<QSpinBox *>())
            if (spin->prefix().startsWith("Transpose")) { spin->setValue(halftones); return; }
        QFAIL("transposition not found");
    }
    void refresh() { QVERIFY(QMetaObject::invokeMethod(window.data(), "update", Qt::DirectConnection)); }
    void pressKey(int note) { RtMidiIn::instance->queue.push_back({144, (unsigned char)note, 80}); refresh(); }
    void releaseKey(int note) { RtMidiIn::instance->queue.push_back({128, (unsigned char)note, 0}); refresh(); }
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
    QColor background() { return child<DisplayArea>("displayArea")->grab().toImage().pixelColor(50, 50); }
    bool isAKeyColored(std::function<bool(const QColor &)> expected)
    {
        const QImage image = child<DisplayArea>("displayArea")->grab().toImage();
        int count = 0;
        for (int y = image.height() * 0.9; y < image.height(); y++)
            for (int x = 0; x < image.width(); x++) if (expected(image.pixelColor(x, y))) count++;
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
    static const std::vector<MidiMsg> &sent() { return RtMidiOut::instance->sent; }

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
        for (const char *action : {"pause", "stop", "forward", "back", "slider", "transpose", "track", "mode", "other song", "empty row"})
            QTest::newRow(action) << QString(action);
    }
    void noNoteIsStuckAfter()
    {
        QFETCH(QString, action);
        launch({song({{0, 0.01, 9, 60}, {0, 0.01, 9, 64}, {0, 9, 20, 65}}), song({{0, 5, 6, 70}}, 1, {}, "other.mid")});
        trigger("actionPlay_Pause");
        QTRY_COMPARE(sounding(sent()).size(), size_t(2));

        // no event loop from here: the song cannot go on before the check
        if (action == "pause") trigger("actionPlay_Pause");
        if (action == "stop") trigger("actionStop");
        if (action == "forward") trigger("actionSkip_Fwd");
        if (action == "back") trigger("actionSkip_Back");
        if (action == "slider") slider()->setValue(900);
        if (action == "transpose") transpose(3);
        if (action == "track") choose("All Tracks", 1);
        if (action == "mode") choose("Listen to the song", 1);
        if (action == "other song") selectRow(1);
        if (action == "empty row") selectRow(emptyRow());
        QVERIFY(sounding(sent()).empty());
    }

    void pedalIsReleasedOnPause()
    {
        const MidiMsg pedalDown = {0xB5, 64, 127}, pedalUp = {0xB5, 64, 0};
        launch({song({{0, 9, 10, 60}}, 1, [](smf::MidiFile &f) { f.addController(0, 10, 5, 64, 127); })});
        trigger("actionPlay_Pause");
        QTRY_VERIFY(std::count(sent().begin(), sent().end(), pedalDown) == 1);
        trigger("actionPlay_Pause");
        QVERIFY(sent().back() == pedalUp);
    }

    void emptyRowStopsTheSong()
    {
        QList<Note> notes;
        for (int i = 0; i < 500; i++) notes << Note{0, i * 0.01, i * 0.01 + 0.005, 60};
        launch({song(notes)});
        trigger("actionPlay_Pause");
        QTRY_VERIFY(notesOn(sent())[60] > 3);
        selectRow(emptyRow());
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
        choose("Listen to the song", 1);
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

    // ---- Tracks ----

    void tracksAreListedByName()
    {
        launch({song({{1, 0, 1, 60}, {3, 0, 1, 40}}, 4, [](smf::MidiFile &f) {
            f.addTrackName(0, 0, "Title of the song");
            f.addTrackName(1, 0, "Piano right");
        })});
        QStringList tracks;
        for (QComboBox *combo : window->findChildren<QComboBox *>())
            if (combo->itemText(0) == "All Tracks") for (int i = 1; i < combo->count(); i++) tracks << combo->itemText(i);
        QCOMPARE(tracks, QStringList({"1: Piano right", "Track 3"})); // those without notes are hidden

        choose("All Tracks", 2); // track 3
        trigger("actionPlay_Pause");
        QTRY_VERIFY(notesOn(sent()).count(40));
        QVERIFY(!notesOn(sent()).count(60));
    }

    void keysHaveTheColorOfTheirTrack()
    {
        launch({song({{0, 0, 5, 60}, {1, 0, 5, 72}}, 2)});
        trigger("actionPlay_Pause");
        QTest::qWait(50);
        const GameOptions options;
        QVERIFY(isAKeyColored(like(options.MIDINoteColors[0])));
        QVERIFY(isAKeyColored(like(options.MIDINoteColors[1])));
    }

    void keysOfInactiveTracksAreGray()
    {
        launch({song({{0, 0, 5, 60}, {1, 0, 5, 72}}, 2)});
        trigger("actionPlay_Pause");
        QTest::qWait(50);
        QVERIFY(!isAKeyColored(isGray));
        choose("All Tracks", 1);
        refresh();
        QVERIFY(isAKeyColored(isGray));
    }

    void activeTrackWinsWhenBothPlayTheSameKey()
    {
        launch({song({{0, 0, 5, 60}, {1, 0, 5, 60}}, 2)});
        trigger("actionPlay_Pause");
        QTest::qWait(50);
        for (int track : {1, 2})
        {
            choose("All Tracks", track);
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
        trigger("actionColors");
        QCOMPARE(dialogChild<QColorDialog>()->currentColor().rgb(), GameOptions().backgroundColor.rgb());
        QCOMPARE(background().rgb(), GameOptions().backgroundColor.rgb());
        dialogChild<QColorDialog>()->setCurrentColor(QColor(10, 60, 120));
        refresh();
        QCOMPARE(background(), QColor(10, 60, 120));
    }

    void backgroundIsNeverTransparent()
    {
        launch();
        trigger("actionColors");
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
        dialogChild<QCheckBox>()->setChecked(true);
        refresh();
        QVERIFY(!isAKeyColored(like(options.keyboardNoteColor)));
        QVERIFY(isAKeyColored(like(options.MIDINoteColors[1]))); // the track that has this note

        choose("All Tracks", 1);
        refresh();
        QVERIFY(isAKeyColored(like(options.MIDINoteColors[0]))); // the track being played
    }

    // ---- Measures ----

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
        const QList<QTimeEdit *> edits = window->findChildren<QTimeEdit *>();
        QCOMPARE(edits.size(), 2);
        QTimeEdit *from = edits[0], *to = edits[1];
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
            QTest::addRow("output only, %s", when) << false << true << dialog << true;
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
            QPushButton *apply = nullptr;
            for (QWidget *widget : QApplication::topLevelWidgets())
                if (widget->isVisible())
                    for (QPushButton *button : widget->findChildren<QPushButton *>()) if (button->text() == "Apply") apply = button;
            QVERIFY(apply);
            apply->click();
        }
        for (const QString &text : dialogs) QVERIFY2(!text.contains("/issue\""), "dead link");
        dialogs.clear();
        choose("Listen to the song", 1);
        QCOMPARE(dialogs.isEmpty(), available); // otherwise a message asks for a device
    }
};

QTEST_MAIN(TestMainWindow)
#include "tst_mainwindow.moc"
