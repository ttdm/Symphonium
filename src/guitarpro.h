// Reads the Guitar Pro files, versions 3 to 8, as MIDI files: everything else in the application only knows MIDI.
// The repeats are played. The string and the fret of each note are kept, see addPlace() in songnotes.h.

#ifndef GUITARPRO_H
#define GUITARPRO_H

#include <QByteArray>
#include <QString>

namespace smf { class MidiFile; }

namespace GuitarPro
{
    bool isGuitarPro(const QByteArray &beginning); // the first 32 bytes. For the versions 7 and 8, only tells that it is an archive
    bool read(const QByteArray &data, smf::MidiFile &midifile); // false if it cannot be read
}

#endif // GUITARPRO_H
