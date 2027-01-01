#include "songnotes.h"
#include "MIDIFile/include/MidiFile.h"

SharedNotes readNotes(smf::MidiFile &midifile)
{
    auto notes = std::make_shared<SongNotes>();
    for (int i = 0; i < midifile.getTrackCount(); i++)
        for (int j = 0; j < midifile[i].getEventCount(); j++)
        {
            const smf::MidiEvent &event = midifile[i][j];
            if (event.isNoteOn()) notes->push_back({i, event.getP1(), event.seconds, event.seconds + event.getDurationInSeconds(), event.getChannel(), event.getP2()});
        }
    return notes;
}
