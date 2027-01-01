// What was played, saved on the computer and read again
#include "sessions.h"
#include "testsupport.h"

class TestSessions : public QObject
{
    Q_OBJECT

    std::unique_ptr<Sandbox> sandbox;
    const SharedNotes notes = std::make_shared<SongNotes>(SongNotes{{0, 60, 1, 2}});

    Session example(const QString &song = QString(64, 'a'), int minute = 0) const
    {
        Take whole, loop;
        whole.notes = loop.notes = notes;
        whole.played = {{1.25, 1.5, 60, 64, 1, 1}, {2, NAN, 61, -1, 0.25f, 0.7}};
        loop.transpose = -3;
        loop.track = 2;
        loop.begin = 4.5;
        loop.end = 12;
        loop.isInterrupted = true;
        return {song, QString::fromUtf8("F\xc3\xbcr Elise"), QDateTime(QDate(2027, 1, 1), QTime(18, minute, 5, 7)), {whole, loop}};
    }
    static QByteArray content(const QString &path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }
    static void write(const QString &path, const QByteArray &content)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(content);
    }

private slots:
    void init()
    {
        sandbox.reset(new Sandbox);
        QDir(Sessions::folder()).removeRecursively(); // on Windows and macOS it is not in the temporary folder
    }
    void cleanup() { QDir(Sessions::folder()).removeRecursively(); }

    void saveAndLoad()
    {
        const Session session = example();
        QVERIFY(Sessions::save(session));
        QCOMPARE(Sessions::files(session.song), QStringList{Sessions::file(session)});
        const std::optional<Session> read = Sessions::load(Sessions::file(session), notes);
        QVERIFY(read);
        QCOMPARE(read->song, session.song);
        QCOMPARE(read->title, session.title);
        QCOMPARE(read->date, session.date);
        QCOMPARE(read->takes.size(), size_t(2));
        const Take &whole = read->takes[0], &loop = read->takes[1];
        QCOMPARE(whole.notes, notes);
        QCOMPARE(whole.begin, -INFINITY);
        QCOMPARE(whole.end, INFINITY);
        QVERIFY(!whole.isInterrupted);
        QCOMPARE(whole.track, -1);
        QCOMPARE(whole.played.size(), size_t(2));
        QCOMPARE(whole.played[0].time, 1.25);
        QCOMPARE(whole.played[0].end, 1.5);
        QCOMPARE(whole.played[0].pitch, 60);
        QCOMPARE(whole.played[0].level, 64.f);
        QVERIFY(std::isnan(whole.played[1].end));
        QCOMPARE(whole.played[1].level, -1.f);
        QCOMPARE(whole.played[1].confidence, 0.25f);
        QCOMPARE(whole.played[1].speed, 0.7);
        QCOMPARE(loop.transpose, -3);
        QCOMPARE(loop.track, 2);
        QCOMPARE(loop.begin, 4.5);
        QCOMPARE(loop.end, 12.);
        QVERIFY(loop.isInterrupted);
    }

    void onlyTheLastOnesAreKept()
    {
        const QString other(64, 'b');
        QVERIFY(Sessions::save(example(other)));
        for (int i = 0; i < Sessions::KEPT + 3; i++) QVERIFY(Sessions::save(example(QString(64, 'a'), i)));
        const QStringList files = Sessions::files(QString(64, 'a'));
        QCOMPARE(files.size(), Sessions::KEPT);
        QCOMPARE(files.first(), Sessions::file(example(QString(64, 'a'), Sessions::KEPT + 2)));
        QCOMPARE(files.last(), Sessions::file(example(QString(64, 'a'), 3)));
        QCOMPARE(Sessions::files(other).size(), 1);
    }

    void damagedFiles_data()
    {
        QTest::addColumn<QByteArray>("before");
        QTest::addColumn<QByteArray>("after");
        QTest::newRow("other version") << QByteArray("\"version\":1") << QByteArray("\"version\":2");
        QTest::newRow("no song") << QByteArray("\"song\"") << QByteArray("\"sing\"");
        QTest::newRow("pitch") << QByteArray(",60,") << QByteArray(",600,");
        QTest::newRow("half a pitch") << QByteArray(",60,") << QByteArray(",60.5,");
        QTest::newRow("text") << QByteArray("1.25") << QByteArray("\"a\"");
        QTest::newRow("too late") << QByteArray("1.25") << QByteArray("1e300");
        QTest::newRow("no speed") << QByteArray(",0.7]") << QByteArray(",0]");
        QTest::newRow("missing value") << QByteArray(",0.7]") << QByteArray("]");
        QTest::newRow("takes") << QByteArray("\"takes\":[") << QByteArray("\"takes\":[3,");
    }
    void damagedFiles()
    {
        QFETCH(QByteArray, before);
        QFETCH(QByteArray, after);
        QVERIFY(Sessions::save(example()));
        const QString path = Sessions::file(example());
        QByteArray text = content(path);
        QVERIFY(text.contains(before));
        write(path, text.replace(before, after));
        QVERIFY(!Sessions::load(path, notes));
    }

    void cutAnywhere()
    {
        QVERIFY(Sessions::save(example()));
        const QString path = Sessions::file(example());
        const QByteArray text = content(path);
        for (int size = 0; size < text.size(); size++)
        {
            write(path, text.left(size));
            QVERIFY(!Sessions::load(path, notes));
        }
        QVERIFY(!Sessions::load(path + "missing", notes));
    }

    void cannotBeSaved()
    {
        QVERIFY(!Sessions::save(Session()));
        QDir().mkpath(QFileInfo(Sessions::folder()).path());
        write(Sessions::folder(), "a file instead of the folder");
        QVERIFY(!Sessions::save(example()));
        QFile::remove(Sessions::folder());
    }

    void fingerprintIsTheContent()
    {
        const QString a = sandbox->path("a"), b = sandbox->path("b"), c = sandbox->path("c");
        write(a, "song");
        write(b, "song");
        write(c, "other");
        QCOMPARE(Sessions::fingerprint(a), Sessions::fingerprint(b));
        QCOMPARE(Sessions::fingerprint(a).size(), 64);
        QVERIFY(Sessions::fingerprint(a) != Sessions::fingerprint(c));
        QCOMPARE(Sessions::fingerprint(sandbox->path("missing")), QString());
    }

    // ---- With the application ----

    QString song(const QString &name = "a.mid") const
    {
        QList<Note> list;
        for (int i = 0; i < 8; i++) list << Note{0, 1 + i * 0.5, 1.4 + i * 0.5, 60 + i};
        return writeMidi(sandbox->path(name), list);
    }
    static void playSong(GameManager &m, int count)
    {
        m.gameMode = 2;
        m.seek(0);
        for (int i = 0; i < count; i++)
        {
            play(m, 1 + i * 0.5 - m.songTime);
            press(m, 60 + i);
            release(m, 60 + i);
        }
    }

    void previousSession()
    {
        {
            GameManager m;
            load(m, song());
            playSong(m, 5);
            m.seek(0);
            playSong(m, 7); // closed without stopping it
        }
        GameManager m;
        QStringList messages;
        int reviews = 0;
        m.notifyAboutSessions = [&](const QString &text) { messages << text; };
        m.takeReviewed = [&]() { reviews++; };
        load(m, song("moved.mid"));
        m.reviewPreviousSession();
        m.waitForReviews();
        QCOMPARE(reviews, 1);
        QCOMPARE(m.reviewed->take.played.size(), size_t(7));
        QCOMPARE(m.reviewed->summary.correct, 7);

        const QStringList files = Sessions::files(Sessions::fingerprint(song()));
        QCOMPARE(files.size(), 1);
        QCOMPARE(Sessions::load(files[0], m.songNotes)->takes.size(), size_t(2));
        write(files[0], "{");
        m.reviewPreviousSession(); // already known
        QVERIFY(!m.isReviewing());
        m.selectMIDIFile(song());
        m.reviewPreviousSession();
        m.waitForReviews();
        QVERIFY(!m.reviewed);
        QCOMPARE(messages.size(), 1);
        QVERIFY(messages[0].contains(QFileInfo(files[0]).fileName()));
    }

    void failureIsToldOnce()
    {
        QDir().mkpath(QFileInfo(Sessions::folder()).path());
        write(Sessions::folder(), "");
        GameManager m;
        QStringList messages;
        m.notifyAboutSessions = [&](const QString &text) { messages << text; };
        load(m, song());
        for (int i = 0; i < 2; i++) playSong(m, 6);
        m.seek(0);
        m.waitForReviews();
        QCOMPARE(messages.size(), 1);
        QVERIFY(m.reviewed);
        QFile::remove(Sessions::folder());
    }
};

QTEST_GUILESS_MAIN(TestSessions)
#include "tst_sessions.moc"
