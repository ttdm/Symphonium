// The Review mode in the main window: when it opens, and what it shows
#include "testsupport.h"

#include <QAbstractButton>
#include <QAction>
#include <QButtonGroup>
#include <QCheckBox>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimeEdit>
#include <QToolTip>

#include <cmath>

#include "displayarea.h"
#include "librarypanel.h"
#include "reviewpanel.h"
#include "sessions.h"
#include "symphonium.h"
#include "widgets.h"

class TestReviewPanel : public QObject
{
    Q_OBJECT

    QScopedPointer<Sandbox> sandbox;
    QScopedPointer<Symphonium> window;
    static constexpr double LENGTH = 41; // of the song

    template <class T> T *child(const char *name)
    {
        T *widget = window->findChild<T *>(name);
        if (!widget) qFatal("%s not found", name);
        return widget;
    }
    // 80 notes, one each half second: the right hand, then the left one
    QString song(const QString &name = "song.mid", int first = 72)
    {
        QList<Note> notes;
        for (int i = 0; i < 40; i++) notes << Note{1, i * 1., i + 0.4, first + i % 5} << Note{2, i + 0.5, i + 0.9, 48 + i % 5};
        return writeMidi(sandbox->path(name), notes, 3, [](smf::MidiFile &file) {
            file.addTrackName(1, 0, "Right <b>hand</b>");
            file.addTrackName(2, 0, "Left hand");
            file.addNoteOn(0, int(LENGTH * 1000) - 1, 9, 42, 1); // percussion, only to have a known duration
            file.addNoteOff(0, int(LENGTH * 1000), 9, 42, 0);
        });
    }
    // Yesterday: 30 ms late, and a difficult passage around 20 s
    void playYesterday(const QString &path)
    {
        smf::MidiFile file;
        QVERIFY(GameManager::readMIDIFile(file, path));
        file.doTimeAnalysis();
        file.linkNotePairs();
        Take take;
        take.notes = readNotes(file);
        for (const SongNote &note : *take.notes)
        {
            if (note.isPercussion()) continue;
            const long i = std::lround(note.start * 2) + 1; // from 1
            if (i == 41 || i == 43 || i == 45) continue; // missed
            const bool isLate = i == 42 || i == 44;
            PlayedNote played;
            played.time = note.start + (isLate ? 0.15 : 0.03);
            played.end = note.end + (isLate ? 0.15 : 0.03);
            played.pitch = note.pitch + (i == 46 ? 1 : 0);
            played.level = 80;
            take.played.push_back(played);
        }
        QVERIFY(Sessions::save({Sessions::fingerprint(path), "song", QDateTime::currentDateTime().addDays(-1), {take}}));
    }
    void launch(const QStringList &files)
    {
        GameOptions options;
        options.timeB4Restart = 0;
        options.MIDIinPortName = "Keyboard";
        options.MIDIoutPortName = "Synth";
        options.visibleTime = 4;
        options.fileLibrary = files;
        QVERIFY(options.saveConfig());
        window.reset(new Symphonium);
        window->resize(1200, 800);
        window->show();
        selectSong(files[0]);
    }
    void selectSong(const QString &path) { emit child<LibraryPanel>("libraryPanel")->songSelected(path); }
    QAbstractButton *mode(int i) { return child<QFrame>("modes")->findChildren<QAbstractButton *>()[i]; }
    bool isReviewing() { return mode(3)->isChecked(); }
    void review() // the one of yesterday
    {
        mode(3)->click();
        QTRY_VERIFY(child<QScrollArea>("reviewSummary")->isVisible());
    }
    QAbstractButton *button(const QString &text, QWidget *parent = nullptr)
    {
        for (QAbstractButton *each : (parent ? parent : window.data())->findChildren<QAbstractButton *>()) if (each->text() == text && each->isVisible()) return each;
        qFatal("no button %s", qPrintable(text));
        return nullptr;
    }
    QStringList texts(QWidget *parent)
    {
        QStringList all;
        for (QLabel *label : parent->findChildren<QLabel *>()) all << label->text();
        return all;
    }
    QStringList summary() { return texts(child<QScrollArea>("reviewSummary")->widget()); }
    QString valueOf(const QString &name) { const QStringList all = summary(); return all.value(all.indexOf(name) + 1); }
    double now() // seconds, read from the slider
    {
        QMetaObject::invokeMethod(window.data(), "update", Qt::DirectConnection);
        return child<QSlider>("slider")->value() / 1000. * LENGTH;
    }
    QStringList messages() { return window->findChild<MessageBar *>()->messages(); }
    void key(int key) { QTest::keyClick(window.data(), Qt::Key(key)); }
    void pressKey(int pitch)
    {
        RtMidiIn::instance->receive({144, (unsigned char)pitch, 80});
        RtMidiIn::instance->receive({128, (unsigned char)pitch, 0});
    }

private slots:
    void init() { sandbox.reset(new Sandbox); QDir(Sessions::folder()).removeRecursively(); }
    void cleanup()
    {
        window.reset();
        QDir(Sessions::folder()).removeRecursively();
        sandbox.reset();
    }

    void nothingToReview()
    {
        launch({song()});
        mode(3)->click();
        QVERIFY(isReviewing());
        QTRY_VERIFY(child<QLabel>("reviewEmpty")->text().startsWith("Nothing to review yet"));
        QVERIFY(child<QLabel>("reviewEmpty")->isVisible());
        QVERIFY(!child<QScrollArea>("reviewSummary")->isVisible());
        QVERIFY(child<LibraryPanel>("libraryPanel")->isVisible()); // to choose another song
        mode(0)->click();
        QVERIFY(!child<QLabel>("reviewEmpty")->isVisible());
    }

    void summaryOfThePreviousSession()
    {
        const QString path = song();
        playYesterday(path);
        RtMidiIn::ports = {}; // no MIDI device is needed
        RtMidiOut::ports = {};
        launch({path});
        review();
        QCOMPARE(valueOf("Right"), "76 of 80");
        QCOMPARE(valueOf("Wrong"), "1");
        QCOMPARE(valueOf("Missed"), "3");
        QCOMPARE(valueOf("Extra"), "0");
        QCOMPARE(valueOf("Usually late by"), "30 ms");
        QVERIFY(!summary().contains("Not sure"));
        QVERIFY(summary().filter("Nothing to compare").size() == 1); // all the velocities are the same
        QVERIFY(summary().contains("missed: 3, wrong: 1"));
        QVERIFY(now() > 17 && now() < 21); // the difficult passage
        QVERIFY(!child<LibraryPanel>("libraryPanel")->isVisible()); // the summary takes its place

        mode(0)->click();
        QVERIFY(!child<QScrollArea>("reviewSummary")->isVisible());
        QVERIFY(!child<QWidget>("reviewTimeline")->isVisible());
        QVERIFY(child<LibraryPanel>("libraryPanel")->isVisible());
        QVERIFY(child<DisplayArea>("displayArea")->isVisible());
    }

    void otherSong()
    {
        const QString path = song(), other = song("other.mid", 60);
        playYesterday(path);
        launch({path, other});
        review();
        selectSong(other);
        QVERIFY(isReviewing());
        QVERIFY(!child<QScrollArea>("reviewSummary")->isVisible());
        QTRY_VERIFY(child<QLabel>("reviewEmpty")->text().startsWith("Nothing to review yet"));
        selectSong(path);
        QTRY_VERIFY(child<QScrollArea>("reviewSummary")->isVisible());
    }

    void songsAreChangedQuickly()
    {
        const QString path = song(), other = song("other.mid", 60);
        playYesterday(path);
        // the other song has many sessions where nothing was played: the worker is still reading them when the song changes again
        const QString id = Sessions::fingerprint(other);
        QVERIFY(Sessions::save({id, "other", QDateTime::currentDateTime().addDays(-1), {}}));
        QCOMPARE(Sessions::files(id).size(), 1);
        for (int i = 0; i < 1000; i++) QVERIFY(QFile::copy(Sessions::files(id)[0], QString("%1/%2-%3.json").arg(Sessions::folder(), id).arg(i)));
        launch({path, other});
        review();
        selectSong(other);
        selectSong(path);
        QTRY_VERIFY(child<QScrollArea>("reviewSummary")->isVisible());
    }

    void tabsAndList()
    {
        const QString path = song();
        playYesterday(path);
        launch({path});
        review();
        button("Volume")->click();
        QVERIFY(!child<QCheckBox>("removeOffset")->isVisible());
        QVERIFY(child<QWidget>("reviewTimeline")->isVisible());
        button("List of mistakes")->click();
        QTableWidget *list = child<QTableWidget>("reviewMistakes");
        QVERIFY(list->isVisible());
        QVERIFY(!child<DisplayArea>("displayArea")->isVisible());
        QCOMPARE(list->rowCount(), 6); // 3 missed, 1 wrong, 2 clearly late
        QCOMPARE(list->item(0, 1)->text(), "C5");
        QCOMPARE(list->item(0, 2)->text(), "Not played");
        QCOMPARE(list->item(1, 2)->text(), "150 ms late");
        QCOMPARE(list->item(5, 2)->text(), "Played: D#3, 30 ms late");

        // the usual difference is removed from the list too
        QCheckBox *removeOffset = child<QCheckBox>("removeOffset");
        QCOMPARE(removeOffset->text(), "Remove my usual difference (30 ms)");
        removeOffset->click();
        QCOMPARE(list->item(1, 2)->text(), "120 ms late");
        removeOffset->click();

        emit list->cellClicked(0, 0);
        QVERIFY(!list->isVisible());
        QVERIFY(child<DisplayArea>("displayArea")->isVisible());
        QVERIFY(button("Time")->isChecked());
        QVERIFY(std::abs(now() - 19) < 0.1); // one second before
    }

    void tracks()
    {
        const QString path = song();
        playYesterday(path);
        launch({path});
        review();
        QFrame *tracks = child<QFrame>("reviewTracks");
        QVERIFY(tracks->isVisible());
        button("List of mistakes")->click();
        button("Left hand", tracks)->click();
        QTableWidget *list = child<QTableWidget>("reviewMistakes");
        QCOMPARE(list->rowCount(), 3); // 2 late, 1 wrong
        button("All", tracks)->click();
        QCOMPARE(list->rowCount(), 6);
    }

    void arrows()
    {
        const QString path = song();
        playYesterday(path);
        launch({path});
        review();
        const double start = now(), tolerance = 0.1; // the precision of the slider
        child<QAction>("actionSkip_Fwd")->trigger(); // its shortcut is Right
        QVERIFY(std::abs(now() - start - 0.8) < tolerance);
        child<QAction>("actionSkip_Back")->trigger();
        QVERIFY(std::abs(now() - start) < tolerance);
        window->setFocus();
        key(Qt::Key_Up);
        QVERIFY(std::abs(now() - start - 4) < tolerance);
        key(Qt::Key_Down);
        QVERIFY(std::abs(now() - start) < tolerance);
        for (int i = 0; i < 30; i++) key(Qt::Key_Down);
        QCOMPARE(now(), 0.);

        // the widgets keep their own keys
        QSpinBox *speed = child<QSpinBox>("speed");
        const int before = speed->value();
        QTest::keyClick(speed, Qt::Key_Up);
        QVERIFY(speed->value() > before);
        QCOMPARE(now(), 0.);

        // in the other modes, nothing has changed
        mode(0)->click();
        child<QAction>("actionSkip_Fwd")->trigger();
        QVERIFY(std::abs(now() - LENGTH / 10) < tolerance);
        key(Qt::Key_Up);
        QVERIFY(std::abs(now() - LENGTH / 10) < tolerance);
    }

    void timeline()
    {
        const QString path = song();
        playYesterday(path);
        launch({path});
        review();
        QWidget *timeline = child<QWidget>("reviewTimeline");
        timeline->grab();
        const int y = timeline->height() / 2;
        QTest::mouseClick(timeline, Qt::LeftButton, {}, QPoint(timeline->width() * 3 / 4, y));
        const double clicked = now();
        QVERIFY(clicked > 24 && clicked < 36);
        QTest::mousePress(timeline, Qt::LeftButton, {}, QPoint(timeline->width() * 3 / 4, y));
        const QPointF target(timeline->width() / 3, y);
        QMouseEvent drag(QEvent::MouseMove, target, timeline->mapToGlobal(target), Qt::NoButton, Qt::LeftButton, {});
        QApplication::sendEvent(timeline, &drag);
        QVERIFY(now() < clicked - 5);
        QTest::mouseMove(timeline, QPoint(0, y));
        QTest::mouseClick(timeline, Qt::LeftButton, {}, QPoint(0, y));
        QCOMPARE(now(), 0.);
        QTest::mouseClick(timeline, Qt::LeftButton, {}, QPoint(timeline->width() - 1, y));
        QVERIFY(now() <= LENGTH);
    }

    void bubble_data()
    {
        QTest::addColumn<QString>("instrument");
        QTest::newRow("piano") << "piano";
        QTest::newRow("bass") << "bass4";
    }
    void bubble()
    {
        QFETCH(QString, instrument);
        const QString path = song();
        playYesterday(path);
        GameOptions options;
        options.instrument = instrument;
        options.saveConfig();
        launch({path});
        QComboBox *instruments = child<QComboBox>("instrument");
        instruments->setCurrentIndex(instruments->findData(instrument));
        emit instruments->activated(instruments->currentIndex());
        review();
        DisplayArea *area = child<DisplayArea>("displayArea");
        area->grab();
        QPointF found(-1, -1);
        for (int y = 0; y < area->height() && found.x() < 0; y += 4) for (int x = 0; x < area->width(); x += 4) if (area->resultAt(QPointF(x, y))) { found = QPointF(x, y); break; }
        QVERIFY(found.x() >= 0);
        const QImage before = area->grab().toImage();
        QMouseEvent move(QEvent::MouseMove, found, area->mapToGlobal(found), Qt::NoButton, Qt::NoButton, {});
        QApplication::sendEvent(area, &move);
        QVERIFY2(QToolTip::text().endsWith("ms late"), qPrintable(QToolTip::text()));
        QVERIFY(area->grab().toImage() != before); // the outline
        QEvent leave(QEvent::Leave);
        QApplication::sendEvent(area, &leave);
        QCOMPARE(area->grab().toImage(), before);
    }

    void replayAPassage()
    {
        const QString path = song();
        playYesterday(path);
        launch({path});
        child<QSpinBox>("speed")->setValue(110);
        review();
        button("Replay at 70%")->click();
        QVERIFY(mode(2)->isChecked());
        QCOMPARE(child<QSpinBox>("speed")->value(), 70);
        QVERIFY(child<QAbstractButton>("loop")->isChecked());
        const int begin = QTime(0, 0).secsTo(child<QTimeEdit>("loopBegin")->time()), end = QTime(0, 0).secsTo(child<QTimeEdit>("loopEnd")->time());
        QVERIFY2(begin >= 17 && begin <= 20 && end >= 22 && end <= 26, qPrintable(QString("%1 %2").arg(begin).arg(end)));
        QCOMPARE(messages(), QStringList("This passage is repeated at 70% of the speed."));

        button("Back to the review")->click();
        QVERIFY(isReviewing());
        QCOMPARE(child<QSpinBox>("speed")->value(), 110);
        QVERIFY(!child<QAbstractButton>("loop")->isChecked());
        QCOMPARE(valueOf("Right"), "76 of 80");
        QCOMPARE(messages(), QStringList());
    }

    // ---- With the real time ----

    QString shortSong()
    {
        QList<Note> notes;
        for (int i = 0; i < 8; i++) notes << Note{0, 0.2 + i * 0.1, 0.25 + i * 0.1, 60 + i};
        return writeMidi(sandbox->path("short.mid"), notes);
    }
    void opensAtTheEnd()
    {
        launch({shortSong()});
        mode(2)->click();
        child<QAction>("actionPlay_Pause")->trigger();
        for (int i = 0; i < 8; i++) { pressKey(60 + i); QTest::qWait(60); }
        QVERIFY(!isReviewing());
        QTRY_VERIFY_WITH_TIMEOUT(isReviewing(), 10000);
        QVERIFY(child<QScrollArea>("reviewSummary")->isVisible());
        QCOMPARE(messages(), QStringList());
    }

    void onlyAMessageAfterAStop()
    {
        QList<Note> notes;
        for (int i = 0; i < 100; i++) notes << Note{0, i * 0.1, i * 0.1 + 0.05, 60 + i % 12};
        launch({writeMidi(sandbox->path("long.mid"), notes)});
        mode(2)->click();
        child<QAction>("actionPlay_Pause")->trigger();
        for (int i = 0; i < 10; i++) { pressKey(60 + i); QTest::qWait(60); }
        child<QAction>("actionStop")->trigger();
        QTRY_COMPARE(messages(), QStringList("What you played was compared with the song."));
        QVERIFY(mode(2)->isChecked());
        button("See the review")->click();
        QVERIFY(isReviewing());
        QVERIFY(child<QScrollArea>("reviewSummary")->isVisible());
        QCOMPARE(messages(), QStringList());
    }
};

QTEST_MAIN(TestReviewPanel)
#include "tst_reviewpanel.moc"
