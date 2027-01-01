// What was played is kept on this computer, one JSON file per session: a song, from its choice to the next one.
// The notes are kept, not the statistics: the old sessions will benefit from a better comparison.

#ifndef SESSIONS_H
#define SESSIONS_H

#include "review.h"

#include <QDateTime>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

struct Session
{
    QString song;  // fingerprint of its file, so that it can be moved. Empty if there is no song
    QString title; // only to help the user to recognize the file
    QDateTime date;
    std::vector<Take> takes;
};

namespace Sessions
{
    constexpr int KEPT = 20; // for each song

    QString folder();
    QString fingerprint(const QString &path); // empty if it cannot be read
    QString file(const Session &session);     // the same during the whole session
    QStringList files(const QString &song);   // the most recent first

    // Replaces the file of the session, and removes the oldest ones of the song. The previous file stays if it fails.
    bool save(const Session &session);

    // Nothing if the file is damaged. "notes" are those of the song, that the file does not contain
    std::optional<Session> load(const QString &file, const SharedNotes &notes);
}

#endif // SESSIONS_H
