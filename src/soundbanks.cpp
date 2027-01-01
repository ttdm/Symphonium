#include "soundbanks.h"
#include "archive.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QNetworkReply>
#include <QStandardPaths>
#include <QStorageInfo>

QString SoundBanks::folder()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/symphonium/soundbanks";
}

// Given with the application: next to it, or where the packages of Linux and macOS put it
QString SoundBanks::mainBank()
{
    const QString application = QCoreApplication::applicationDirPath();
    for (const QString &folder : {application + "/soundbanks", application + "/../soundbanks", application + "/../share/symphonium/soundbanks",
                                  application + "/../Resources/soundbanks", folder()})
        if (QFile::exists(folder + "/GeneralUser-GS.sf2")) return QDir::cleanPath(folder + "/GeneralUser-GS.sf2");
    return QString();
}

QList<SoundBank> &SoundBanks::downloadable()
{
    static const QString freepats = "https://freepats.zenvoid.org/Piano/";
    static QList<SoundBank> banks = {
        {"musescore", "MuseScore General", "S. Christian Collins, Frank Wen..., MIT", "MuseScore_General.sf3",
         QUrl("https://ftp.osuosl.org/pub/musescore/soundfont/MuseScore_General/MuseScore_General.sf3"),
         "5b85b6c2c61d10b2b91cddd41efcce7b25cd31c8271d511c73afafbef20b6fa3", 39900972, 39900972},
        {"upright", "Upright piano KW", "Gonzalo, Roberto (FreePats), CC0", "UprightPianoKW-20220221.sf2",
         QUrl(freepats + "UprightPianoKW/UprightPianoKW-SF2-20220221.7z"),
         "17c084c6e4205233dc49b34e4bc44a9b2d7c7a2c02b04729ecda77079b07c826", 28832466, 57377848},
        {"ydp", "YDP grand piano", "Zenph Studios, Roberto (FreePats), CC BY 3.0", "YDP-GrandPiano-20160804.sf2",
         QUrl(freepats + "YDP-GrandPiano/YDP-GrandPiano-SF2-20160804.tar.bz2"),
         "d243dc3e182a60df2a16e92828c1821cf3eb5748b45e2e2bdcfa9cf7af056026", 36737684, 118398836},
        {"salamander", "Salamander grand piano", "Alexander Holm, Roberto (FreePats), CC BY 3.0", "SalamanderGrandPiano-V3+20200602.sf2",
         QUrl(freepats + "SalamanderGrandPiano/SalamanderGrandPiano-SF2-V3%2B20200602.tar.xz"),
         "15edb061d7ba60d58332f72dba8f8ce40988048cc703f935e6320f37d650e213", 310397984, 1266462334},
    };
    return banks;
}

QString SoundBanks::path(const QString &choice)
{
    if (QDir::isAbsolutePath(choice)) return QFile::exists(choice) ? choice : QString();
    for (const SoundBank &bank : downloadable())
        if (bank.id == choice && QFile::exists(folder() + '/' + bank.fileName)) return folder() + '/' + bank.fileName;
    return QString();
}

bool SoundBanks::isBank(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const QByteArray beginning = file.read(12);
    return beginning.startsWith("RIFF") && beginning.endsWith("sfbk");
}

// ---- Download ----

void SoundBankDownload::start(const SoundBank &newBank)
{
    cancel();
    bank = newBank;
    isCancelled = false;
    attempt++;
    hash.reset();
    const QString folder = SoundBanks::folder();
    const bool isArchive = bank.size != bank.downloadSize;
    file.setFileName(folder + '/' + bank.fileName + ".download");
    if (!QDir().mkpath(folder) || !file.open(QIODevice::WriteOnly)) { finish(tr("Unable to write in this folder: %1").arg(QDir::toNativeSeparators(folder))); return; }
    const qint64 available = QStorageInfo(folder).bytesAvailable();
    if (available >= 0 && available < bank.downloadSize + (isArchive ? bank.size : 0)) { finish(tr("There is not enough space on the disk.")); return; }

    reply = network.get(QNetworkRequest(bank.url));
    connect(reply, &QNetworkReply::readyRead, this, &SoundBankDownload::read);
    connect(reply, &QNetworkReply::finished, this, &SoundBankDownload::check);
}

void SoundBankDownload::read()
{
    const QByteArray data = reply->readAll();
    hash.addData(data);
    if (file.write(data) != data.size() || file.size() > bank.downloadSize) reply->abort(); // calls check()
    else emit progress(int(100 * file.size() / bank.downloadSize));
}

void SoundBankDownload::check()
{
    if (reply->error() == QNetworkReply::NoError) read();
    const bool isReceived = reply->error() == QNetworkReply::NoError;
    reply->deleteLater();
    reply = nullptr;
    const bool isWritten = file.flush();
    const qint64 size = file.size();
    file.close();
    if (!isReceived) { finish(tr("The download failed. Check your Internet connection, then try again.")); return; }
    if (!isWritten || size != bank.downloadSize || hash.result().toHex() != bank.sha256) { finish(tr("The file received is not the expected one. It was deleted.")); return; }

    const QString downloaded = file.fileName(), result = SoundBanks::folder() + '/' + bank.fileName;
    if (bank.size == bank.downloadSize) // not an archive
    {
        QFile::remove(result);
        finish(QFile::rename(downloaded, result) ? QString() : tr("The file received is not the expected one. It was deleted."));
        return;
    }
    extraction = std::thread([this, downloaded, result, size = bank.size, number = attempt]() {
        const QString part = result + ".part";
        bool isDone = extractSoundBank(downloaded, part, isCancelled) && QFileInfo(part).size() == size;
        if (isDone)
        {
            QFile::remove(result);
            isDone = QFile::rename(part, result);
        }
        if (!isDone) QFile::remove(part);
        if (isCancelled) return;
        QMetaObject::invokeMethod(this, [this, isDone, number]() {
            if (number != attempt || !extraction.joinable()) return; // cancelled in the meantime
            extraction.join();
            finish(isDone ? QString() : tr("The file received is not the expected one. It was deleted."));
        }, Qt::QueuedConnection);
    });
}

void SoundBankDownload::finish(const QString &error)
{
    file.close();
    file.remove();
    bank = SoundBank();
    emit finished(error);
}

void SoundBankDownload::cancel()
{
    isCancelled = true;
    if (extraction.joinable()) extraction.join();
    if (reply)
    {
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
        reply = nullptr;
    }
    if (!isRunning()) return;
    file.close();
    file.remove();
    bank = SoundBank();
}
