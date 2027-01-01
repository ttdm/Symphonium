#include "songnotes.h"
#include "MIDIFile/include/MidiFile.h"

#include <map>

static const int PRIVATE_META = 0x7F; //"sequencer specific" event
static const std::string PLACE = "\x7DSymphoniumPlace"; //0x7D : not a manufacturer

void addPlace(smf::MidiFile &midifile, int track, int tick, int pitch, int string, int stringCount, int fret)
{
    std::string content = PLACE;
    for (int value : {pitch, string, stringCount, fret}) content += char(value);
    midifile.addMetaEvent(track, tick, PRIVATE_META, content);
}

SharedNotes readNotes(smf::MidiFile &midifile)
{
    auto notes = std::make_shared<SongNotes>();
    for (int i = 0; i < midifile.getTrackCount(); i++)
    {
        std::multimap<std::pair<int, int>, std::string> places; //by tick and pitch
        for (int j = 0; j < midifile[i].getEventCount(); j++)
        {
            smf::MidiEvent &event = midifile[i][j];
            if (!event.isMetaMessage() || event.getMetaType() != PRIVATE_META) continue;
            const std::string content = event.getMetaContent();
            if (content.size() == PLACE.size() + 4 && content.compare(0, PLACE.size(), PLACE) == 0)
                places.insert({{event.tick, content[PLACE.size()]}, content.substr(PLACE.size() + 1)});
        }
        for (int j = 0; j < midifile[i].getEventCount(); j++)
        {
            const smf::MidiEvent &event = midifile[i][j];
            if (event.isNoteOn()) notes->push_back({i, event.getP1(), event.seconds, event.seconds + event.getDurationInSeconds(), event.getChannel(), event.getP2()});
            const auto place = event.isNoteOn() ? places.find({event.tick, event.getP1()}) : places.end();
            if (place == places.end()) continue;
            SongNote &note = notes->back();
            note.string = place->second[0];
            note.stringCount = place->second[1];
            note.fret = place->second[2];
            places.erase(place); //the same note may be played on two strings
        }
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
