// The results of the Review mode, drawn on the piano and on the neck
#include "testsupport.h"

#include "displayarea.h"
#include "instrument.h"

class TestReviewView : public QObject
{
    Q_OBJECT

    const QColor onTime{"#E4DFD2"}, late{"#D98A12"}, early{"#4A90F0"}, mistake{"#E0405A"}, uncertain{"#8A8A90"};
    QScopedPointer<Sandbox> sandbox;
    QScopedPointer<GameManager> manager;

    static int countColor(const QImage &image, const QColor &color)
    {
        int count = 0;
        for (int y = 0; y < image.height(); y++)
            for (int x = 0; x < image.width(); x++)
            {
                const QColor c = image.pixelColor(x, y);
                if (std::abs(c.red() - color.red()) + std::abs(c.green() - color.green()) + std::abs(c.blue() - color.blue()) < 8) count++;
            }
        return count;
    }
    QImage draw(const char *instrument, SharedReview review = nullptr)
    {
        manager->options.instrument = instrument;
        manager->review = review;
        DisplayArea area;
        area.resize(1000, 640);
        area.getParamsFromManager(manager.data());
        return area.grab().toImage();
    }
    static SharedReview review(std::vector<NoteResult> results, std::vector<PlayedNote> played = {})
    {
        return std::make_shared<Review>(Review{std::move(played), std::move(results)});
    }
    static PlayedNote played(double time, int pitch) { PlayedNote note; note.time = time; note.pitch = pitch; return note; }
    static NoteResult result(NoteKind kind, int expected, int played = -1, double timing = NAN) { return {kind, expected, played, timing}; }

private slots:
    void init()
    {
        manager.reset();
        sandbox.reset(new Sandbox);
        manager.reset(new GameManager);
        load(*manager, writeMidi(sandbox->path("a.mid"), {{0, 1, 2, 36}, {0, 2.2, 3.2, 40}, {0, 3.4, 4.4, 43}}));
        manager->songTime = 0.9;
    }
    void cleanup() { manager.reset(); }

    void colorTellsTheResult_data()
    {
        QTest::addColumn<QString>("instrument");
        QTest::addColumn<int>("kind");
        QTest::addColumn<double>("timing");
        QTest::addColumn<QColor>("color");
        for (const QString instrument : {"piano", "bass4"})
        {
            const auto row = [&](const char *name, NoteKind kind, double timing, const QColor &color) {
                QTest::newRow(qPrintable(instrument + ", " + name)) << instrument << int(kind) << timing << color;
            };
            row("on time", NoteKind::Correct, 0.049, onTime);
            row("timing without meaning", NoteKind::Correct, NAN, onTime);
            row("late", NoteKind::Correct, 0.08, late);
            row("early", NoteKind::Correct, -0.08, early);
            row("wrong pitch", NoteKind::WrongPitch, 0.2, mistake);
            row("missed", NoteKind::Missed, NAN, mistake);
            row("uncertain", NoteKind::Uncertain, NAN, uncertain);
        }
    }
    void colorTellsTheResult()
    {
        QFETCH(QString, instrument);
        QFETCH(int, kind);
        QFETCH(double, timing);
        QFETCH(QColor, color);
        const bool isPlayed = NoteKind(kind) == NoteKind::Correct || NoteKind(kind) == NoteKind::WrongPitch;
        const QImage before = draw(qPrintable(instrument), review({}));
        const QImage after = draw(qPrintable(instrument), review({result(NoteKind(kind), 0, isPlayed ? 0 : -1, timing)}, {played(1.1, 37)}));
        for (const QColor &each : {onTime, late, early, mistake, uncertain})
        {
            const int added = countColor(after, each) - countColor(before, each);
            if (each == color) QVERIFY2(added > 60, qPrintable(QString::number(added)));
            else QVERIFY2(added < 60, qPrintable(each.name() + " " + QString::number(added)));
        }
    }

    void notesWithoutResultAreDrawnAsUsual() // another track, outside of the loop...
    {
        QVERIFY(draw("piano", review({})) == draw("piano"));
        for (const char *instrument : {"piano", "bass4"}) QVERIFY(draw(instrument, review({result(NoteKind::Missed, 1)})) != draw(instrument, review({})));
    }

    void stringsHaveNoColorInAReview() // late and early look like two of them
    {
        const QImage usual = draw("bass4"), reviewed = draw("bass4", review({}));
        for (const Instrument::String &string : Instrument::find("bass4").strings)
        {
            QVERIFY(countColor(usual, string.color) > 500);
            QVERIFY(countColor(reviewed, string.color) < 20);
        }
        QVERIFY(draw("bass4") == usual); // they come back
    }

    void volumesInsteadOfTimings()
    {
        NoteResult loud = result(NoteKind::Correct, 0, 0, -0.2), quiet = result(NoteKind::Correct, 1, 1, 0.2), balanced = result(NoteKind::Correct, 2, 2, 0.2);
        loud.level = 20;
        quiet.level = -20;
        balanced.level = 14;
        const SharedReview all = review({loud, quiet, balanced}, {played(0.8, 36), played(2.4, 40), played(3.6, 43)});
        for (const char *instrument : {"piano", "bass4"})
        {
            manager->isLevelReview = false;
            const QImage timings = draw(instrument, all);
            manager->isLevelReview = true;
            const QImage volumes = draw(instrument, all);
            QVERIFY(volumes != timings);
            for (const QColor &color : {onTime, late, early}) QVERIFY(countColor(volumes, color) > 100);
        }
        manager->isLevelReview = false;
    }

    void onlyOneTrack()
    {
        load(*manager, writeMidi(sandbox->path("two.mid"), {{0, 1, 2, 60}, {1, 1, 2, 40}}, 2));
        manager->songTime = 0.9;
        manager->gameMode = GameManager::REVIEW;
        const SharedReview both = review({result(NoteKind::Missed, 0), result(NoteKind::Correct, 1, 0, 0.1), result(NoteKind::Extra, -1, 1)}, {played(1.1, 40), played(2.5, 62)});
        manager->selectedTrack = 0;
        const int mistakes = countColor(draw("piano", both), mistake);
        QVERIFY(mistakes > 50);
        manager->selectedTrack = 1;
        QVERIFY(countColor(draw("piano", both), late) < 10);
        QVERIFY(countColor(draw("piano", both), mistake) > 50);
        manager->selectedTrack = 2;
        QVERIFY(countColor(draw("piano", both), late) > 100);
        QCOMPARE(countColor(draw("piano", both), mistake), 0); // the extra note looks like the other track
    }

    void playedTimeIsInSecondsOfTheSong() // the timing is in real seconds: only its text and its color are used
    {
        const auto late = [&](double time, double speed) {
            PlayedNote note = played(time, 36);
            note.speed = speed;
            return draw("piano", review({result(NoteKind::Correct, 0, 0, 0.2)}, {note}));
        };
        QVERIFY(late(1.2, 1) == late(1.2, 0.5));
        QVERIFY(late(1.2, 1) != late(1.1, 0.5));
        QVERIFY(draw("bass4", review({result(NoteKind::Extra, -1, 0)}, {played(1.5, 41)})) != draw("bass4", review({result(NoteKind::Extra, -1, 0)}, {played(2, 41)})));
    }

    void extraNoteHasNoPlaceOnTheNeck()
    {
        // F is on a single fret of each string, but nobody knows which one: only the octave would change its place
        const QImage low = draw("bass4", review({result(NoteKind::Extra, -1, 0)}, {played(1.5, 29)}));
        const QImage high = draw("bass4", review({result(NoteKind::Extra, -1, 0)}, {played(1.5, 41)}));
        QVERIFY(low == high);
        QVERIFY(low != draw("bass4", review({})));
        QVERIFY(draw("piano", review({result(NoteKind::Extra, -1, 0)}, {played(1.5, 37)})) != draw("piano", review({result(NoteKind::Extra, -1, 0)}, {played(1.5, 41)})));
    }

    void wrongIndexesAreIgnored()
    {
        const SharedReview wrong = review({result(NoteKind::Correct, 99, 0, 0.2), result(NoteKind::Missed, -1), result(NoteKind::Extra, -1, 7), result(NoteKind::Extra, -1)}, {played(1.2, 36)});
        for (const char *instrument : {"piano", "bass4"}) QVERIFY(draw(instrument, wrong) == draw(instrument, review({})));
        QVERIFY(!draw("bass4", review({result(NoteKind::WrongPitch, 0, 42), result(NoteKind::WrongPitch, 1)})).isNull());
    }

    void reviewEndsWithItsSong()
    {
        manager->review = review({result(NoteKind::Missed, 0)});
        load(*manager, writeMidi(sandbox->path("b.mid"), {{0, 1, 2, 50}}));
        QVERIFY(!manager->review);
    }

    void everythingIsDrawnInAllSizes()
    {
        std::vector<PlayedNote> notes = {played(0.5, 0), played(1.1, 127), played(1.2, 36), played(2.3, 20), played(3.3, 60), played(3.31, 61)};
        const SharedReview all = review({result(NoteKind::Extra, -1, 0), result(NoteKind::WrongPitch, 0, 1), result(NoteKind::Uncertain, 1), result(NoteKind::Correct, 2, 4, -0.1),
                                         result(NoteKind::Extra, -1, 5), result(NoteKind::Extra, -1, 2), result(NoteKind::Extra, -1, 3)}, notes);
        for (const Instrument &instrument : Instrument::all())
            for (const QSize &size : {QSize(1, 1), QSize(120, 90), QSize(300, 2000), QSize(2500, 300)})
                for (const double time : {0., 1.1, 3.35})
                {
                    manager->options.instrument = instrument.id;
                    manager->review = all;
                    manager->songTime = time;
                    DisplayArea area;
                    area.resize(size);
                    area.getParamsFromManager(manager.data());
                    QVERIFY(!area.grab().isNull());
                }
    }
};

QTEST_MAIN(TestReviewView)
#include "tst_reviewview.moc"
