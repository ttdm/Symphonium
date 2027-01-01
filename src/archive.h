// Takes the sound bank out of the archive in which it is published: .7z, .tar.xz or .tar.bz2

#ifndef ARCHIVE_H
#define ARCHIVE_H

#include <QString>

#include <atomic>

// Writes the first .sf2 of the archive to "output". Can take a minute: not for the thread of the interface.
// Returns false if it is not possible or if "isCancelled" becomes true, and then "output" is removed.
bool extractSoundBank(const QString &archive, const QString &output, const std::atomic<bool> &isCancelled);

#endif // ARCHIVE_H
