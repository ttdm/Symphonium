#include "sessions.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

#include <cmath>

static const int VERSION = 1;

QString Sessions::folder() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/symphonium/sessions"; }

QString Sessions::fingerprint(const QString &path)
{
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file)) return QString();
    return QString::fromLatin1(hash.result().toHex());
}

QString Sessions::file(const Session &session)
{
    return QString("%1/%2-%3.json").arg(folder(), session.song, session.date.toUTC().toString("yyyyMMdd-HHmmss-zzz"));
}

QStringList Sessions::files(const QString &song)
{
    QStringList paths;
    if (song.isEmpty()) return paths;
    const QDir dir(folder());
    for (const QString &name : dir.entryList({song + "-*.json"}, QDir::Files, QDir::Name | QDir::Reversed)) paths << dir.filePath(name);
    return paths;
}

// JSON has neither NAN nor INFINITY: null
static QJsonValue number(double value, double precision = 1e6) { return std::isfinite(value) ? QJsonValue(std::round(value * precision) / precision) : QJsonValue(); }

static QJsonObject write(const Take &take)
{
    QJsonArray notes;
    for (const PlayedNote &note : take.played)
        notes << QJsonArray{number(note.time), number(note.end), note.pitch, number(note.level), number(note.confidence), number(note.speed)};
    return {{"track", take.track}, {"transpose", take.transpose}, {"begin", number(take.begin)}, {"end", number(take.end)},
            {"interrupted", take.isInterrupted}, {"notes", notes}};
}

bool Sessions::save(const Session &session)
{
    if (session.song.isEmpty() || !QDir().mkpath(folder())) return false;
    QJsonArray takes;
    for (const Take &take : session.takes) takes << write(take);
    const QJsonObject content{{"version", VERSION}, {"date", session.date.toString(Qt::ISODateWithMs)}, {"song", session.song}, {"title", session.title},
                              {"noteFields", QJsonArray{"time", "end", "pitch", "level", "confidence", "speed"}}, {"takes", takes}};

    QSaveFile file(Sessions::file(session)); // written next to the previous one, then renamed
    if (!file.open(QIODevice::WriteOnly)) return false;
    file.write(QJsonDocument(content).toJson(QJsonDocument::Compact));
    if (!file.commit()) return false;

    const QStringList all = files(session.song);
    for (const QString &old : all.mid(KEPT)) QFile::remove(old);
    return true;
}

// ---- Reading: nothing of the file is trusted ----

static bool isInside(const QJsonValue &value, double min, double max) { return value.isDouble() && value.toDouble() >= min && value.toDouble() <= max; }
static bool isWhole(const QJsonValue &value, int min, int max) { return isInside(value, min, max) && value.toDouble() == std::floor(value.toDouble()); }
static const double DAY = 86400; // no song is so long

static bool read(const QJsonArray &from, PlayedNote &note)
{
    if (from.size() != 6) return false;
    const bool hasEnd = !from[1].isNull();
    if (!isInside(from[0], -DAY, DAY) || (hasEnd && !isInside(from[1], from[0].toDouble(), DAY)) || !isWhole(from[2], 0, 127)
        || !isInside(from[3], -1, 127) || !isInside(from[4], 0, 1) || !isInside(from[5], 0.001, 1000)) return false;
    note.time = from[0].toDouble();
    note.end = hasEnd ? from[1].toDouble() : NAN;
    note.pitch = from[2].toInt();
    note.level = float(from[3].toDouble());
    note.confidence = float(from[4].toDouble());
    note.speed = from[5].toDouble();
    return true;
}

static bool read(const QJsonObject &from, Take &take)
{
    const QJsonValue begin = from["begin"], end = from["end"];
    if (!isWhole(from["track"], -1, 65535) || !isWhole(from["transpose"], -127, 127) || !from["interrupted"].isBool() || !from["notes"].isArray()) return false;
    if (!(begin.isNull() || isInside(begin, -DAY, DAY)) || !(end.isNull() || isInside(end, -DAY, DAY))) return false;
    take.track = from["track"].toInt();
    take.transpose = from["transpose"].toInt();
    if (!begin.isNull()) take.begin = begin.toDouble();
    if (!end.isNull()) take.end = end.toDouble();
    take.isInterrupted = from["interrupted"].toBool();
    for (const QJsonValue &value : from["notes"].toArray())
    {
        PlayedNote note;
        if (!read(value.toArray(), note)) return false;
        take.played.push_back(note);
    }
    return true;
}

std::optional<Session> Sessions::load(const QString &path, const SharedNotes &notes)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
    const QJsonObject content = QJsonDocument::fromJson(file.readAll()).object(); // empty if it is not JSON
    if (content["version"].toInt() != VERSION || !content["takes"].isArray()) return std::nullopt;

    Session session;
    session.song = content["song"].toString();
    session.title = content["title"].toString();
    session.date = QDateTime::fromString(content["date"].toString(), Qt::ISODateWithMs);
    if (session.song.isEmpty() || !session.date.isValid()) return std::nullopt;
    for (const QJsonValue &value : content["takes"].toArray())
    {
        Take take;
        take.notes = notes;
        if (!value.isObject() || !read(value.toObject(), take)) return std::nullopt;
        session.takes.push_back(std::move(take));
    }
    return session;
}
