#include "gamemanager.h"
#include "guitarpro.h"

#include <QDebug>
#include <QRegularExpression>
#include <QFile>
#include <QStringDecoder>

#include <algorithm>
#include <cmath>
#include <sstream>

static const int PERCUSSION = 9; //channel 10 for the musicians : each note is an instrument, without pitch

GameManager::GameManager()
{
    transpose = 0;
    isMIDIPlaying = false;
    gameMode = 0;
    handsInplay = 2;
    RTFactor = 1.0;
    isIntervalOn = false;
    isMidiSelectedFileValid = false;
    qtime.start();
    midiClock.start();
    selectedTrack = 0;
    isMIDIDeviceReady = false;
    midiInPort = -1;
    midiOutPort = -1;
    userVolumeMultiplier = 1.;
    restreamMIDIIn = false;
    for (int i = 0; i < 16; i++)
    {
        lastMIDIVolume[i] = 64;
        sentVolume[i] = -1;
    }
}

GameManager::~GameManager()
{
    if (midiout) silence();

    //Clean up RTMIDI
    delete midiin;
    delete midiout;
}

//ALSA adds the "client:port" numbers at the end of the names, and they change from one launch to another.
QString GameManager::portNameWithoutNumber(QString name)
{
    static const QRegularExpression number(" \\d+:\\d+$");
    return name.remove(number);
}

//returns -1 if the port is not found
template <class Port> static int findPort(Port *port, const QString &wantedName)
{
    std::vector<QString> names;
    for (unsigned int i = 0; i < port->getPortCount(); i++)
    {
        try {
            names.push_back(QString::fromStdString(port->getPortName(i)));
        }
        catch ( RtMidiError &error ) {
            names.push_back(QString());
        }
    }
    if (wantedName.isEmpty()) return -1;
    //the exact name first : two identical devices only differ by their number
    for (size_t i = 0; i < names.size(); i++) if (!names[i].compare(wantedName, Qt::CaseInsensitive)) return i;
    for (size_t i = 0; i < names.size(); i++) if (!GameManager::portNameWithoutNumber(names[i]).compare(GameManager::portNameWithoutNumber(wantedName), Qt::CaseInsensitive)) return i;
    return -1;
}

//first port of a real device, or 0.
//"Midi Through" (Linux) only sends back what it receives, and the "RtMidi" ports are ours
template <class Port> static int defaultPort(Port *port)
{
    for (unsigned int i = 0; i < port->getPortCount(); i++)
    {
        const QString name = QString::fromStdString(port->getPortName(i));
        if (!name.contains("Midi Through") && !name.contains("RtMidi")) return i;
    }
    return 0;
}

bool GameManager::connectRTMIDIatStart()
{
    const int inId = findPort(midiin, options.MIDIinPortName);
    const int outId = findPort(midiout, options.MIDIoutPortName);

    //exit if no correspoding port has been found :
    if (options.MIDIinPortName.isEmpty() && options.MIDIoutPortName.isEmpty()) return false;
    if (inId == -1 && !options.MIDIinPortName.isEmpty()) return false;
    if (outId == -1 && !options.MIDIoutPortName.isEmpty()) return false;

    return connectRTMIDIobjects2ports(inId,outId);
}

void GameManager::connectRTMIDIToDefault(){
    // if we have at least an output MIDI port, connect to it.
    // else display a message box
    if (midiout->getPortCount() == 0) {
        notify(QObject::tr("No MIDI device found: you can watch the songs, but not hear or play them."));
        return;
    }
    connectRTMIDIobjects2ports(midiin->getPortCount() == 0 ? -1 : defaultPort(midiin), defaultPort(midiout),
                               options.MIDIinPortName.isEmpty() && options.MIDIoutPortName.isEmpty());
}

//"remember" : false if the user did not choose these ports, to find the saved ones the next time they are plugged in
bool GameManager::connectRTMIDIobjects2ports(int inId, int outId, bool remember)
{
    bool inFail = false;
    bool outFail = false;
    //the "note off" of the keys held on the previous keyboard will not be received
    heldKeys.clear();
    currPressedNotes.clear();
    wrongNotes.clear();
    //RtMidi ignores openPort if a port is already open
    if (midiin->isPortOpen()) midiin->closePort();
    if (midiout->isPortOpen()) midiout->closePort();
    try {
        if (inId >= 0) midiin->openPort(inId);
    }
    catch ( RtMidiError &error ) {
      error.printMessage();
      inFail = true;
    }
    try {
        if (outId >= 0) midiout->openPort(outId);
    }
    catch ( RtMidiError &error ) {
      error.printMessage();
      outFail = true;
    }

    //one port is enough : an output to listen to the songs, or an input to play them
    isMIDIDeviceReady = midiin->isPortOpen() || midiout->isPortOpen();

    if (outFail){
        notify(QObject::tr("Unable to connect to this MIDI output. Please choose another device."));
    }
    else if (inFail) {
        notify(QObject::tr("Unable to connect to this MIDI keyboard. Please choose another device."));
    }
    midiInName = midiin->isPortOpen() ? QString::fromStdString(midiin->getPortName(inId)) : QString();
    midiOutName = midiout->isPortOpen() ? QString::fromStdString(midiout->getPortName(outId)) : QString();
    for (Instrument &instrument : sentInstruments) instrument = Instrument(); //of the previous device
    hasJumped = true;
    setVolume();
    if (inFail||outFail) return false; //don't update the config and display error msg

    if (!remember) return true;

    // update config if needed
    if (portNameWithoutNumber(options.MIDIinPortName).compare(portNameWithoutNumber(midiInName), Qt::CaseInsensitive)
        || portNameWithoutNumber(options.MIDIoutPortName).compare(portNameWithoutNumber(midiOutName), Qt::CaseInsensitive)) options.isConfigModified = true;
    options.MIDIinPortName = midiInName;
    options.MIDIoutPortName = midiOutName;

    return true;
}

//first compiled MIDI API that is not the dummy one.
//It has to be given explicitly : otherwise RtMidi falls back to the dummy API when no device is plugged in at launch.
static RtMidi::Api systemMIDIApi()
{
    std::vector<RtMidi::Api> apis;
    RtMidi::getCompiledApi(apis);
    for (RtMidi::Api api : apis) if (api != RtMidi::RTMIDI_DUMMY) return api;
    return RtMidi::RTMIDI_DUMMY;
}

//returns false if the system MIDI is unavailable. In that case the objects are dummies (no port, messages ignored),
//so that midiin and midiout can always be used.
bool GameManager::createRTMIDIobjects()
{
    bool success = true;
    // RtMidiIn constructor
    try {
      midiin = new RtMidiIn(systemMIDIApi());
    }
    catch ( RtMidiError &error ) {
      error.printMessage();
      midiin = new RtMidiIn(RtMidi::RTMIDI_DUMMY);
      success = false;
    }
    // RtMidiOut constructor
    try {
      midiout = new RtMidiOut(systemMIDIApi());
    }
    catch ( RtMidiError &error ) {
      error.printMessage();
      midiout = new RtMidiOut(RtMidi::RTMIDI_DUMMY);
      success = false;
    }

    return success;
}

//the file is opened by Qt : MidiFile cannot open paths with accents on Windows
bool GameManager::readMIDIFile(smf::MidiFile &midifile, const QString &path)
{
    midifile.clear();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const QByteArray beginning = file.peek(32);
    if (GuitarPro::isGuitarPro(beginning))
    {
        //do not read every archive of a folder
        if (beginning.startsWith("PK") && !path.endsWith(".gp", Qt::CaseInsensitive)) return false;
        return GuitarPro::read(file.readAll(), midifile);
    }
    if (!beginning.startsWith("MThd")) return false;
    std::istringstream content(file.readAll().toStdString());
    return midifile.read(content);
}

//The last event is often irrelevant : some files are way longer than their last note.
//doTimeAnalysis() must have been called.
double GameManager::durationInSeconds(smf::MidiFile &midifile)
{
    double duration = 0;
    for (int i = 0; i < midifile.getTrackCount(); i++)
        for (int j = 0; j < midifile[i].getEventCount(); j++)
            if (midifile[i][j].isNoteOn() || midifile[i][j].isNoteOff()) duration = std::max(duration, midifile[i][j].seconds);
    return duration;
}

void GameManager::applyOptions()
{
    userVolumeMultiplier = options.volume / 100.;
    transpose = options.transpose;
    restreamMIDIIn = options.forwardKeyboard;
}

//The measures are counted in ticks, so they follow the changes of tempo of the performance.
void GameManager::findMeasures()
{
    measures.clear();

    struct Signature { double length; int beats; }; //length of a measure in ticks
    std::map<int, Signature> signatures; //by tick
    std::set<int> noteTicks;
    for (int i = 0; i < midifile.getTrackCount(); i++)
    {
        for (int j = 0; j < midifile[i].getEventCount(); j++)
        {
            const smf::MidiEvent &event = midifile[i][j];
            if (event.isNoteOn()) noteTicks.insert(event.tick);
            if (event.isTimeSignature() && event.size() >= 5 && event[3] > 0 && event[4] < 8)
                signatures[event.tick] = {4. * midifile.getTicksPerQuarterNote() * event[3] / (1 << event[4]), event[3]};
        }
    }
    if (signatures.empty() || noteTicks.empty()) return; //guessing 4/4 would often be wrong

    int measuresOnANote = 0;
    int number = 1;
    const double tolerance = midifile.getTicksPerQuarterNote() / 16.;
    for (auto signature = signatures.begin(); signature != signatures.end(); ++signature)
    {
        const auto next = std::next(signature);
        const double length = signature->second.length;
        const double end = next != signatures.end() ? next->first : *noteTicks.rbegin() + 1;
        if (length < 1) { measures.clear(); return; }

        //a single measure shorter than the following ones is a pickup, numbered 0 in the scores
        if (signature == signatures.begin() && next != signatures.end() && end - signature->first <= length && length < next->second.length) number = 0;

        for (int i = 0; signature->first + i * length < end; i++)
        {
            const double tick = signature->first + i * length;
            measures.push_back({midifile.getTimeInSeconds((int)std::lround(tick)), number++, signature->second.beats});
            const auto note = noteTicks.lower_bound((int)std::ceil(tick - tolerance));
            if (note != noteTicks.end() && *note <= tick + tolerance) measuresOnANote++;
        }
    }

    //when a song is recorded without a metronome, the signature is only the default one of the software
    if (measuresOnANote < 0.7 * measures.size()) measures.clear();
}

QString GameManager::trackName(int track)
{
    for (int j = 0; j < midifile[track].getEventCount(); j++)
    {
        if (!midifile[track][j].isTrackName()) continue;
        //MIDI files do not tell their encoding : UTF-8 for the recent ones, Latin-1 for the others
        const QByteArray name = QByteArray::fromStdString(midifile[track][j].getMetaContent());
        QStringDecoder utf8(QStringDecoder::Utf8);
        const QString decoded = utf8(name);
        return (utf8.hasError() ? QString::fromLatin1(name) : decoded).simplified();
    }
    return QString();
}

bool GameManager::trackHasNotes(int track)
{
    for (int j = 0; j < midifile[track].getEventCount(); j++) if (midifile[track][j].isNoteOn()) return true;
    return false;
}

void GameManager::selectMIDIFile(QString path)
{
    silence();

    //read selected MIDI file and deal with error
    //error should never happen since all files in library have already been opened by midifile but you never know.
    const bool success = readMIDIFile(midifile, path);
    songNotes = std::make_shared<SongNotes>();
    review = nullptr; //its indexes are the ones of the previous notes
    if ( !success )
    {
        notify(QObject::tr("Unable to read this file."));
            return;
    }

    //change the selected file to VALID since it is read by the midifile reader :
    isMidiSelectedFileValid = true;

    midifile.doTimeAnalysis(); //get time in second for all events
    midifile.linkNotePairs(); //get note durations
    songNotes = readNotes(midifile);

    songDuration = durationInSeconds(midifile);

    findMeasures();

    //if we have a MIDI device, its controller should have been modified to correspond to the previously played music piece so we
    if (isMIDIDeviceReady)
    {
        //reset MIDIdevice controller
        std::vector<unsigned char> RSTmessage(1);
        RSTmessage[0] = 255;
        try {
            midiout->sendMessage( &RSTmessage );
        } catch (...) {
            qDebug() << "error while sending reset message";
        }

        //many devices ignore the reset : put back the default instruments changed by the previous song
        for (int channel = 0; channel < 16; channel++) sendInstrument(channel, Instrument());

        //set the volume back to Default * user defined volume choice.
        for (unsigned char &volume : lastMIDIVolume) volume = 64; //64 = default volume (according to MIDI documentation)
        setVolume();
    }

    //reset game variables
    delayTime = 0;
    successNoteCount=0;
    errorNoteCount=0;
    missedNoteCount=0;
    currPressedNotes.clear();
    songTime = - options.timeB4Restart/2.0;
    selectedTrack = 0;
    for (int i = 0; i < 16; i++)
    {
        lastMIDIVolume[i] = 64; //default volume
    }
}

void GameManager::update()
{
    // qDebug() << "in manager update";

    // Whatever the state, if possible, read MIDI IN.
    // it update currPressedNotes which allow to display the pressed keys
    // and it allow to listen to MIDI in if forwarded to MIDI out
    if (isMIDIDeviceReady)
    {
        readMIDIin();
        updateVolume();
    }

    if (!isMIDIPlaying)//Don't to anything else if no MIDIfile is currently played
    {
        qtime.restart(); //but update the clock so that the first time step when playing will be correct.
        return;
    }
    const double elapsed = qtime.nsecsElapsed()/1e9; //not in ms : at 250Hz, the truncation slows the song down
    qtime.restart();
    advance(elapsed);
}

//send a message to the MIDI output
void GameManager::send(const std::vector<unsigned char> &message)
{
    if (!message.empty()) sentInstruments[message[0] & 0x0f].read(message);
    //remember what silence() will have to stop
    if (message.size() == 3)
    {
        const int status = message[0] & 0xf0, channel = message[0] & 0x0f;
        if (status == 0x90) soundingNotes.insert({channel, message[1]});
        if (status == 0x80) soundingNotes.erase({channel, message[1]});
        if (status == 0xb0 && message[1] == 64)
        {
            if (message[2] > 0) pedalChannels.insert(channel);
            else pedalChannels.erase(channel);
        }
    }
    sendRaw(message);
}

void GameManager::sendRaw(const std::vector<unsigned char> &message)
{
    sentMessages.push_back({message, midiClock.elapsed()});
    if (sentMessages.size() > 1000) sentMessages.pop_front(); //when there is no input to compare them with
    try {
        midiout->sendMessage( &message );
    } catch (...) {
        qDebug() << "error while sending 1 MIDI msg";
    }
}

//true if the notes at this time have to be played
bool GameManager::isInInterval(double time) const
{
    return !isIntervalOn || (time >= intInitTime && time <= intFinalTime);
}

//pitch of a note of the song once transposed, possibly out of 0..127. Transposing percussion would change the instruments.
int GameManager::transposed(const smf::MidiEvent &event, int transpose)
{
    return event.getP1() + (event.getChannel() == PERCUSSION ? 0 : transpose);
}

//send an event of the MIDI file, after applying the transposition and the volume chosen by the user
void GameManager::sendEvent(const smf::MidiEvent &event)
{
    if (event.empty()) return;
    if (event[0] == 255) return; //meta events are not for the synthesizer (255 would even reset it)

    std::vector<unsigned char> message(event.begin(), event.end());
    if (event.isNoteOn() || event.isNoteOff())
    {
        const int note = transposed(event, transpose);
        if (event.isNoteOn() && !isInInterval(event.seconds)) return; //note offs are always sent
        if (note < 0 || note > 127) return; //does not exist once transposed
        //by default, everything on the first channel, the only one that some digital pianos play. The percussion would be wrong notes.
        const int channel = options.separateChannels() || event.getChannel() == PERCUSSION ? event.getChannel() : 0;
        message = {(unsigned char)((event.isNoteOn() ? 0x90 : 0x80) + channel), (unsigned char)note, (unsigned char)event.getP2()};
    }
    else if (event[0] == 0xF7) //raw bytes : 0xF7 is only a marker of the MIDI file
    {
        message.erase(message.begin());
        if (message.empty()) return;
    }
    else if ((event[0] & 0xf0) == 0xb0 && event.getP1() == 7) //volume
    {
        const int channel = event[0] & 0x0f;
        lastMIDIVolume[channel] = event.getP2();
        message[2] = sentVolume[channel] = channelVolume(channel);
    }
    send(message);
}

//Listen : the chosen tracks. Learn and Play : the other ones
bool GameManager::isPlayedByTheSong(int track) const
{
    if (gameMode == 0) return selectedTrack == 0 || selectedTrack - 1 == track;
    return selectedTrack != 0 && selectedTrack - 1 != track;
}

//returns false if the message does not change the instrument
bool GameManager::Instrument::read(const std::vector<unsigned char> &message)
{
    if (message.size() == 2 && (message[0] & 0xf0) == 0xc0) program = message[1];
    else if (message.size() == 3 && (message[0] & 0xf0) == 0xb0 && message[1] == 0) bankHigh = message[2];
    else if (message.size() == 3 && (message[0] & 0xf0) == 0xb0 && message[1] == 32) bankLow = message[2];
    else return false;
    return true;
}

//After a jump, the instruments and the volumes chosen before the current time have not been read
void GameManager::restoreInstruments()
{
    hasJumped = false;

    songChannels.clear();
    std::vector<const smf::MidiEvent *> changes;
    for (int i = 0; i < midifile.getTrackCount(); i++)
    {
        const bool isPlayed = isPlayedByTheSong(i);
        for (int j = 0; j < midifile[i].getEventCount(); j++)
        {
            const smf::MidiEvent &event = midifile[i][j];
            if (isPlayed && event.isNoteOn()) songChannels.insert(event.getChannel());
            const bool isVolume = event.size() == 3 && (event[0] & 0xf0) == 0xb0 && event[1] == 7;
            if (event.seconds < songTime && (Instrument().read(event) || (isVolume && isPlayed))) changes.push_back(&event);
        }
    }
    //Learn and Play, without separate channels : the instrument of the first channel is the one of the player
    if (gameMode != 0 && !options.separateChannels()) return;

    std::stable_sort(changes.begin(), changes.end(), [](const smf::MidiEvent *a, const smf::MidiEvent *b) { return a->seconds < b->seconds; });
    Instrument instruments[16];
    for (const smf::MidiEvent *event : changes)
    {
        const int channel = event->getChannel();
        if (!instruments[channel].read(*event) && gameMode == 0) lastMIDIVolume[channel] = event->getP2(); //sent by updateVolume()
    }
    for (int channel = 0; channel < 16; channel++)
        if (gameMode == 0 || songChannels.count(channel)) sendInstrument(channel, instruments[channel]);
}

//only sends what the device does not know yet
void GameManager::sendInstrument(int channel, const Instrument &instrument)
{
    const Instrument sent = sentInstruments[channel];
    const auto isKnown = [](int wanted, int sent) { return wanted == sent || (wanted == -1 && sent <= 0); }; //0 is the default value
    if (isKnown(instrument.bankHigh, sent.bankHigh) && isKnown(instrument.bankLow, sent.bankLow) && isKnown(instrument.program, sent.program)) return;
    const auto value = [](int wanted) { return (unsigned char)std::max(wanted, 0); };
    if (!isKnown(instrument.bankHigh, sent.bankHigh)) send({(unsigned char)(0xb0 + channel), 0, value(instrument.bankHigh)});
    if (!isKnown(instrument.bankLow, sent.bankLow)) send({(unsigned char)(0xb0 + channel), 32, value(instrument.bankLow)});
    send({(unsigned char)(0xc0 + channel), value(instrument.program)}); //the bank is only used by the next program
}

//play the next "elapsed" seconds (real time, before applying the speed factor)
void GameManager::advance(double elapsed)
{
    if (hasJumped) restoreInstruments();
    if (gameMode==0) // listen
    {
       prevsongTime = songTime;
       songTime += elapsed*RTFactor;
   }

   //play MIDI OUT and compare MIDI IN to midifile.
   if (gameMode == 1) // Learn
   {
        learnClock += elapsed;
        //compute the expected time = future time if no mistakes
        const double expectedSongTime = songTime + elapsed*RTFactor;

        //the song goes on if each note of this time step has its own key press
        std::set<int> notesToPlay;
        for (const auto &note : notesToLearn(songTime, expectedSongTime)) notesToPlay.insert(note.second);
        bool increaseTime = true;
        for (int note : notesToPlay) if (!hasPress(note)) increaseTime = false;

        prevsongTime = songTime; //when waiting for the player, the other tracks have nothing new to play
        if (increaseTime)
        {
            for (int note : notesToPlay)
            {
                keyPresses[note].erase(keyPresses[note].begin());
                lastLearned[note] = songTime;
            }
            songTime = expectedSongTime;
        }
    }
    else if (gameMode == 2) // Play
    {
      //update time, time allways increasing.
       prevsongTime = songTime;
       songTime += elapsed*RTFactor;

       for (int i = 0; i <midifile.getTrackCount(); i ++) //for all the midifile
       {
            for (int j = 0; j < midifile[i].getEventCount(); j++ )
            {
                if ( selectedTrack == 0 || selectedTrack - 1 == i) //for the active track(s)
                {
                    //TODO compute sucess indicators
                }
            }
       }
   }

   for (int i = 0; i < midifile.getTrackCount(); i++)
   {
       const bool isPlayed = isPlayedByTheSong(i);
       for (int j = 0; j < midifile[i].getEventCount(); j++)
       {
           const smf::MidiEvent &event = midifile[i][j];
           if (event.seconds < prevsongTime || event.seconds >= songTime) continue;
           if (isPlayed && (gameMode == 0 || event.isNoteOn() || event.isNoteOff())) sendEvent(event);
           else if (options.separateChannels() && Instrument().read(event) && songChannels.count(event.getChannel())) sendEvent(event); //can be in any track
       }
   }

   //same time limit for all modes; only time increase may change.
   if (songTime > songDuration + options.timeB4Restart/2.0)
   {
       silence();
       songTime = - options.timeB4Restart/2.0;
       delayTime = 0;
       successNoteCount=0;
       errorNoteCount=0;
       missedNoteCount=0;
       currPressedNotes.clear();
   }
   if (isIntervalOn && songTime > intFinalTime + options.timeB4Restart/2.0) //when we finish the song :
   {
       silence();
       songTime = intInitTime - options.timeB4Restart/2.0;
       delayTime = 0;
       successNoteCount=0;
       errorNoteCount=0;
       missedNoteCount=0;
       currPressedNotes.clear();
   }
   if (isIntervalOn && songTime < intInitTime - options.timeB4Restart/2.0) songTime = intInitTime - options.timeB4Restart/2.0;
}


int GameManager::channelVolume(int channel) const
{
    return std::min(int(lastMIDIVolume[channel]*userVolumeMultiplier), 127); //127 is max acc to doc.
}

//send the volume of every channel at once, to a device that was just connected
void GameManager::setVolume()
{
    for (int &volume : sentVolume) volume = -1;
    for (int i = 0; i < 16; i++) updateVolume();
}

//Send one volume that changed, if there is one. It is called often : sending the 16 channels at each step of
//the slider would fill the MIDI cable (3125 bytes/s) and delay the notes.
void GameManager::updateVolume()
{
    if (!isMIDIDeviceReady) return;
    for (int i = 0; i < 16; i++)
    {
        const int volume = channelVolume(i);
        if (sentVolume[i] == volume) continue;
        sentVolume[i] = volume;
        const std::vector<unsigned char> message = {(unsigned char)(176 + i), 7, (unsigned char)volume}; //7 = volume
        try {
            midiout->sendMessage( &message );
        } catch (...) {
            qDebug() << "error while sending volume message to channel "  << i;
        }
        return;
    }
}

static const double PRESS_TOLERANCE = 0.5; //how early a key can be pressed, in real seconds
static const double SAME_NOTE = 0.03; //closer notes of the same pitch are only one key press (two tracks in unison), in song seconds

//notes (time, pitch) that the player has to play between two times, sorted
std::set<std::pair<double,int>> GameManager::notesToLearn(double begin, double end)
{
    std::set<std::pair<double,int>> notes;
    for (int i = 0; i < midifile.getTrackCount(); i++)
    {
        if (selectedTrack != 0 && selectedTrack - 1 != i) continue;
        for (int j = 0; j < midifile[i].getEventCount(); j++)
        {
            const smf::MidiEvent &event = midifile[i][j];
            if (event.seconds < begin || event.seconds >= end) continue;
            if (!event.isNoteOn() || !isInInterval(event.seconds)) continue;
            if (selectedTrack == 0 && event.getChannel() == PERCUSSION) continue; //expected only if its track is chosen
            const int note = transposed(event, transpose);
            if (note < 0 || note > 127) continue; //does not exist once transposed
            const auto last = lastLearned.find(note);
            if (last != lastLearned.end() && event.seconds - last->second < SAME_NOTE) continue; //already played
            notes.insert({event.seconds, note});
        }
    }
    return notes;
}

//Learn mode : a key press is kept for a coming note, or is wrong
void GameManager::learnKeyPressed(int note)
{
    //coming notes : those of the next half second, and at least the next chord
    const double soon = songTime + PRESS_TOLERANCE*RTFactor;
    std::set<std::pair<double,int>> notes = notesToLearn(songTime, soon);
    if (notes.empty())
    {
        notes = notesToLearn(songTime, songDuration + 1);
        if (!notes.empty()) notes.erase(notes.lower_bound({notes.begin()->first + SAME_NOTE, -1}), notes.end());
    }

    size_t expected = 0;
    double previous = -1e9;
    for (const auto &coming : notes)
    {
        if (coming.second != note || coming.first - previous < SAME_NOTE) continue;
        previous = coming.first;
        expected++;
    }

    hasPress(note); //forget the old ones
    if (keyPresses[note].size() < expected) keyPresses[note].push_back(learnClock);
    else if (expected == 0) wrongNotes.insert(note);
}

//Learn mode : is there a key press that has not been used yet ?
//It is valid as long as the key is held, or for a short time after a brief press
bool GameManager::hasPress(int note)
{
    std::vector<double> &presses = keyPresses[note];
    const bool isHeld = currPressedNotes.count(note) > 0;
    while (!presses.empty() && learnClock - presses.front() > PRESS_TOLERANCE && !(isHeld && presses.size() == 1)) presses.erase(presses.begin());
    return !presses.empty();
}

//Some devices, and "Midi Through" on Linux, send back what they receive : these messages do not come from the player
bool GameManager::isEcho(const std::vector<unsigned char> &message)
{
    const qint64 maxDelay = 30; //ms. A device answers in a few ms, nobody repeats a key that fast
    while (!sentMessages.empty() && midiClock.elapsed() - sentMessages.front().second > maxDelay) sentMessages.pop_front();
    for (auto sent = sentMessages.begin(); sent != sentMessages.end(); ++sent)
    {
        if (sent->first != message) continue;
        sentMessages.erase(sent);
        return true;
    }
    return false;
}

//The channel depends on the settings of the keyboard. A keyboard that plays two sounds at once
//can send each key on two channels : this is only one key press.
void GameManager::keyPressed(int channel, int note)
{
    const qint64 maxDelay = 20; //ms
    const qint64 now = midiClock.elapsed();
    const auto last = lastKeyPresses.find(note);
    const bool isSameKey = last != lastKeyPresses.end() && last->second.first != channel && now - last->second.second <= maxDelay;
    heldKeys.insert({note, channel});
    currPressedNotes.insert(note);
    if (isSameKey) return;
    lastKeyPresses[note] = {channel, now};
    if (gameMode == 1 && isMIDIPlaying && isMidiSelectedFileValid) learnKeyPressed(note);
}

void GameManager::keyReleased(int channel, int note)
{
    heldKeys.erase({note, channel});
    const auto other = heldKeys.lower_bound({note, 0});
    if (other != heldKeys.end() && other->first == note) return; //still held on another channel
    currPressedNotes.erase(note); //may be absent : the set is cleared when the song restarts
    wrongNotes.erase(note);
}

void GameManager::readMIDIin(){
    std::vector<unsigned char> oneInput;
    midiin->getMessage(&oneInput);
    while (oneInput.size() != 0)  //which means that we have a MIDI message to decrypt
    {
        const bool echo = isEcho(oneInput);
        if (restreamMIDIIn && !echo) sendRaw(oneInput); //XXX to watch, maybe better to only stream 144 and 128 event types (note in note off).
        const int status = oneInput[0] & 0xf0, channel = oneInput[0] & 0x0f;
        if (oneInput.size() >= 3 && channel != PERCUSSION) //the automatic rhythms of some keyboards are not played by the user
        {
            //some keyboards send a "note on" with a null velocity instead of a "note off"
            if (status == 0x80 || (status == 0x90 && oneInput[2] == 0)) keyReleased(channel, oneInput[1]);
            else if (status == 0x90 && !echo) keyPressed(channel, oneInput[1]);
        }
        midiin->getMessage(&oneInput);
    }
}

//stop the notes started by the song, to call before any jump : their "note off" will not be read
void GameManager::silence()
{
    const std::set<std::pair<int,int>> notes = soundingNotes;
    const std::set<int> channels = pedalChannels;
    for (const auto &note : notes) send({(unsigned char)(0x80 + note.first), (unsigned char)note.second, 0});
    for (int channel : channels) send({(unsigned char)(176 + channel), 64, 0}); //release the sustain pedal

    hasJumped = true;

    //Learn mode : what was pressed before the jump does not count after it
    keyPresses.clear();
    lastLearned.clear();
    wrongNotes.clear();
}

void GameManager::sendStopMessage()
{
    silence();
    for (int channel = 0; channel < 16; channel++) send({(unsigned char)(176 + channel), 123, 0}); //all notes off
}
