#include "soundbanks.h"

#include <QCoreApplication>
#include <QFile>
#include <QStandardPaths>

QString SoundBanks::folder()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/symphonium/soundbanks";
}

// Given with the application: next to it, or where the packages of Linux and macOS put it
static QString findFile(const QString &name)
{
    const QString application = QCoreApplication::applicationDirPath();
    for (const QString &folder : {application + "/soundbanks", application + "/../share/symphonium/soundbanks", application + "/../Resources/soundbanks", SoundBanks::folder()})
        if (QFile::exists(folder + '/' + name)) return folder + '/' + name;
    return QString();
}

QString SoundBanks::mainBank() { return findFile("GeneralUser-GS.sf2"); }
