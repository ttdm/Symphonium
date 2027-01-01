// The sound banks of the built-in synthesizer: which ones exist, where they are on this computer, and how to get them.

#ifndef SOUNDBANKS_H
#define SOUNDBANKS_H

#include <QCryptographicHash>
#include <QFile>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QUrl>

#include <atomic>
#include <thread>

class QNetworkReply;

// Published by someone else, and downloaded from there when the user asks for it
struct SoundBank
{
    QString id, name, credits; // author and licence
    QString fileName;          // in folder()
    QUrl url;                  // of the bank, or of an archive that contains it
    QByteArray sha256;         // of what is at this address
    qint64 downloadSize, size; // in bytes
};

namespace SoundBanks
{
QString folder();   // where the downloaded ones are
QString mainBank(); // path of the one given with the application, that has every instrument. Empty if it is missing
QList<SoundBank> &downloadable();
QString path(const QString &choice); // id of a bank or path of a file. Empty if it is missing
bool isBank(const QString &file);
}

// One at a time. Nothing is kept if it fails or if it is cancelled.
class SoundBankDownload : public QObject
{
    Q_OBJECT
public:
    explicit SoundBankDownload(QObject *parent = nullptr) : QObject(parent) {}
    ~SoundBankDownload() override { cancel(); }
    void start(const SoundBank &bank);
    void cancel(); // without any signal
    bool isRunning() const { return !bank.id.isEmpty(); }
    QString id() const { return bank.id; }

signals:
    void progress(int percent);
    void finished(const QString &error); // empty if the bank can be used

private:
    void read();
    void check();
    void finish(const QString &error);

    SoundBank bank; // without id when nothing is running
    QNetworkAccessManager network;
    QNetworkReply *reply = nullptr;
    QFile file;
    QCryptographicHash hash{QCryptographicHash::Sha256};
    std::thread extraction;
    std::atomic<bool> isCancelled{false};
    int attempt = 0; // to ignore the end of the previous ones
};

#endif // SOUNDBANKS_H
