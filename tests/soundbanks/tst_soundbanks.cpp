// Downloading, checking and choosing the sound banks. Nothing comes from the Internet: the addresses are files.
#include "fakeaudio.h"
#include "preferences.h"
#include "soundbank.h"
#include "soundbanks.h"
#include "testsupport.h"

#include "archive.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>

// What is in the archives of data/
static QByteArray tinyBank()
{
    QByteArray data("RIFF\x98\x86\x01\x00sfbk", 12);
    for (quint32 i = 0; data.size() < 3000; i++)
    {
        const quint32 value = i * i % 65521;
        data += char(value);
        data += char(value >> 8);
    }
    return data;
}

static QByteArray contentOf(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

class TestSoundBanks : public QObject
{
    Q_OBJECT

    QScopedPointer<Sandbox> sandbox;
    QList<SoundBank> realBanks;

    static SoundBank fakeBank(const QString &path, qint64 size)
    {
        const QByteArray content = contentOf(path);
        return {"fake", "Fake piano", "Nobody", "fake.sf2", QUrl::fromLocalFile(path), QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex(), content.size(), size};
    }
    static QStringList files() { return QDir(SoundBanks::folder()).entryList(QDir::Files); }

private slots:
    void init()
    {
        sandbox.reset(new Sandbox);
        QDir(SoundBanks::folder()).removeRecursively(); // not in the sandbox on Windows
        realBanks = SoundBanks::downloadable();
    }
    void cleanup()
    {
        SoundBanks::downloadable() = realBanks;
        sandbox.reset();
    }

    void archives_data()
    {
        QTest::addColumn<QString>("name");
        for (const char *name : {"bank.7z", "bank.tar.xz", "bank.tar.bz2"}) QTest::newRow(name) << name;
    }
    void archives()
    {
        QFETCH(QString, name);
        const QString archive = QFINDTESTDATA("data/" + name), output = sandbox->path("bank.sf2");
        QVERIFY(!archive.isEmpty());
        std::atomic<bool> isCancelled{false};
        QVERIFY(extractSoundBank(archive, output, isCancelled));
        QCOMPARE(contentOf(output), tinyBank());

        // cut or damaged
        const QByteArray content = contentOf(archive);
        for (int i = 0; i < 40; i++)
        {
            QByteArray damaged = content;
            if (i % 2) damaged.truncate(content.size() * i / 80);
            else for (int j = 0; j < 20; j++) damaged[(content.size() * i / 40 + j) % content.size()] = char(i * 7 + j);
            QFile file(sandbox->path("damaged"));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(damaged);
            file.close();
            if (!extractSoundBank(file.fileName(), output, isCancelled)) QVERIFY(!QFile::exists(output));
        }
        isCancelled = true;
        QVERIFY(!extractSoundBank(archive, output, isCancelled));
        QVERIFY(!QFile::exists(output));
    }

    void realBanksAreDescribed()
    {
        QSet<QString> ids;
        for (const SoundBank &bank : realBanks)
        {
            ids << bank.id;
            QCOMPARE(bank.url.scheme(), QString("https"));
            QCOMPARE(bank.sha256.size(), 64);
            QVERIFY(bank.url.isValid() && bank.downloadSize > 0 && bank.size >= bank.downloadSize && !bank.credits.isEmpty());
        }
        QCOMPARE(ids.size(), realBanks.size());
    }

    void download_data()
    {
        QTest::addColumn<QString>("source"); // empty for a bank without archive
        QTest::addColumn<QString>("problem");
        for (const char *name : {"", "bank.7z", "bank.tar.xz", "bank.tar.bz2"}) QTest::addRow("%s", *name ? name : "file") << QString(name) << QString();
        QTest::newRow("other content") << QString() << QString("hash");
        QTest::newRow("too long") << QString() << QString("size");
        QTest::newRow("missing") << QString() << QString("missing");
        QTest::newRow("other size in the archive") << QString("bank.7z") << QString("content");
        QTest::newRow("no space") << QString("bank.7z") << QString("space");
    }
    void download()
    {
        QFETCH(QString, source);
        QFETCH(QString, problem);
        const QString plain = writeBank(sandbox->path("plain.sf2"), {{0, 0, 500}});
        const QString path = source.isEmpty() ? plain : QFINDTESTDATA("data/" + source);
        SoundBank bank = fakeBank(path, source.isEmpty() ? QFileInfo(path).size() : 3000);
        if (problem == "hash") bank.sha256[5] = bank.sha256[5] == 'a' ? 'b' : 'a';
        if (problem == "size") bank.size = bank.downloadSize = 1000;
        if (problem == "missing") bank.url = QUrl::fromLocalFile(sandbox->path("missing"));
        if (problem == "content") bank.size = 2999;
        if (problem == "space") bank.size = qint64(1) << 60;
        SoundBanks::downloadable() = {bank};
        QVERIFY(SoundBanks::path("fake").isEmpty());

        SoundBankDownload download;
        QSignalSpy finished(&download, &SoundBankDownload::finished);
        download.start(bank);
        QTRY_COMPARE(finished.count(), 1);
        QVERIFY(!download.isRunning());
        QCOMPARE(finished.first().first().toString().isEmpty(), problem.isEmpty());
        QCOMPARE(files(), problem.isEmpty() ? QStringList("fake.sf2") : QStringList()); // nothing else is left
        if (problem.isEmpty()) QCOMPARE(contentOf(SoundBanks::path("fake")), source.isEmpty() ? contentOf(plain) : tinyBank());
    }

    void cancelledDownloadLeavesNothing()
    {
        for (int i = 0; i < 30; i++)
        {
            SoundBank bank = fakeBank(QFINDTESTDATA("data/bank.tar.xz"), 3000);
            SoundBankDownload download;
            QSignalSpy finished(&download, &SoundBankDownload::finished);
            download.start(bank);
            for (int j = 0; j < i; j++) QCoreApplication::processEvents(QEventLoop::AllEvents, 1);
            if (finished.count()) { QFile::remove(SoundBanks::folder() + "/fake.sf2"); continue; }
            download.cancel();
            QTest::qWait(1);
            QCOMPARE(finished.count(), 0);
            QFile::remove(SoundBanks::folder() + "/fake.sf2"); // just finished
            QCOMPARE(files(), QStringList());
        }
    }

    void preferences()
    {
        writeBank((QDir().mkpath(SoundBanks::folder()), SoundBanks::folder() + "/GeneralUser-GS.sf2"), {{0, 0, 500}});
        const QString piano = writeBank(sandbox->path("piano.sf2"), {{0, 0, 1000}});
        SoundBanks::downloadable() = {fakeBank(piano, QFileInfo(piano).size())};
        GameManager manager;
        manager.createRTMIDIobjects();
        manager.connectRTMIDIobjects2ports(0, GameManager::SYNTH_PORT);
        QTRY_COMPARE(manager.synth.state(), SynthOutput::Playing);
        QVERIFY(!manager.synth.isTopBankRead());

        Preferences window(manager, {});
        QComboBox *banks = window.findChild<QComboBox *>("soundBank");
        QPushButton *button = window.findChild<QPushButton *>("bank fake");
        QLabel *message = window.findChild<QLabel *>("bankMessage");
        const auto choose = [](QComboBox *combo, const QVariant &value) {
            combo->setCurrentIndex(combo->findData(value));
            emit combo->activated(combo->currentIndex());
        };
        QCOMPARE(banks->currentText(), QString("GeneralUser GS"));
        QCOMPARE(banks->findData("fake"), -1);

        button->click(); // download
        QTRY_VERIFY(banks->findData("fake") != -1);
        QCOMPARE(banks->currentText(), QString("GeneralUser GS")); // it is only proposed
        choose(banks, "fake");
        QCOMPARE(manager.options.soundBank, QString("fake"));
        QTRY_VERIFY(manager.synth.isTopBankRead());
        QVERIFY(message->isHidden());

        button->click(); // delete
        QCOMPARE(manager.options.soundBank, QString());
        QCOMPARE(banks->findData("fake"), -1);
        QTRY_VERIFY(!manager.synth.isTopBankRead());
        QCOMPARE(files(), QStringList("GeneralUser-GS.sf2"));

        SoundBanks::downloadable()[0].sha256.fill('0');
        button->click();
        QTRY_VERIFY(!message->isHidden()); // it is not the expected file
        QCOMPARE(banks->findData("fake"), -1);

        // the other options
        choose(window.findChild<QComboBox *>("soundBuffer"), 512);
        QCOMPARE(manager.options.soundBuffer, 512);
        QTRY_COMPARE(FakeAudio::bufferSize.load(), 512);
        choose(window.findChild<QComboBox *>("reverb"), 30);
        QCOMPARE(manager.options.reverb, 30);

        // the instruments are always separated by the built-in sound, whatever the choice for a device
        QCheckBox *separate = window.findChild<QCheckBox *>("separateChannels");
        QVERIFY(separate->isChecked() && !separate->isEnabled());
        QVERIFY(!manager.options.separateChannelsChoice);
    }

    void choices()
    {
        const QString bank = writeBank(sandbox->path("mine.sf2"), {{0, 0, 500}});
        QCOMPARE(SoundBanks::path(bank), bank);
        QVERIFY(SoundBanks::isBank(bank));
        QCOMPARE(SoundBanks::path(sandbox->path("gone.sf2")), QString());
        QCOMPARE(SoundBanks::path(QString()), QString());
        QCOMPARE(SoundBanks::path("salamander"), QString());
        QVERIFY(!SoundBanks::isBank(__FILE__));
        QVERIFY(!SoundBanks::isBank(sandbox->path("gone.sf2")));
        QVERIFY(SynthOutput::canPlay(bank.toStdString()));
        QVERIFY(!SynthOutput::canPlay(std::string()));
    }
};

QTEST_MAIN(TestSoundBanks)
#include "tst_soundbanks.moc"
