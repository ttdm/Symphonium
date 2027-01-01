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

int findTrack(smf::MidiFile &midifile, int firstProgram, int lastProgram)
{
    for (int i = 0; i < midifile.getTrackCount(); i++)
    {
        int programs[16] = {}; //of each channel
        for (int j = 0; j < midifile[i].getEventCount(); j++)
        {
            const smf::MidiEvent &event = midifile[i][j];
            if (event.isPatchChange()) programs[event.getChannel()] = event.getP1();
            if (!event.isNoteOn()) continue;
            if (event.getChannel() == 9) break; //percussions
            const int program = programs[event.getChannel()];
            if (program >= firstProgram && program <= lastProgram) return i;
        }
    }
    return -1;
}
