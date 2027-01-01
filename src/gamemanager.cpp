#include "gamemanager.h"
#include "guitarpro.h"
#include "soundbanks.h"

#include <QRegularExpression>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringDecoder>

#include <algorithm>
#include <cmath>
#include <sstream>

static const int PERCUSSION = 9; //channel 10 for the musicians : each note is an instrument, without pitch

const QString GameManager::SYNTH_NAME = "builtin";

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
    selectedTrack = 0;
    isMIDIDeviceReady = false;
    midiInPort = -1;
    midiOutPort = -1;
    userVolumeMultiplier = 1.;
    restreamMIDIIn = false;
}

GameManager::~GameManager()
{
    silence();
    stopTake();
    delete midiin; //first : it gives messages to the engine
    engine.setOutput(nullptr);
    engine.sync([this]() { midiOutput.reset(); });
    engine.stop();
}

void GameManager::startEngine()
{
    engine.start();
}

//The speed can change during a take, and a pause does not end it
static bool isSameTake(PlaybackSettings a, const PlaybackSettings &b)
{
    a.isPlaying = b.isPlaying;
    a.speed = b.speed;
    a.separateChannels = b.separateChannels;
    a.volume = b.volume;
    a.hasDevice = b.hasDevice;
    if (!a.isLoopOn && !b.isLoopOn)
    {
        a.loopBegin = b.loopBegin;
        a.loopEnd = b.loopEnd;
    }
    return a == b;
}

void GameManager::sendSettings()
{
    if (isForwarding != restreamMIDIIn || sentKeyboardVolume != options.keyboardVolume)
    {
        isForwarding = restreamMIDIIn;
        sentKeyboardVolume = options.keyboardVolume;
        engine.setForwarding(isForwarding, sentKeyboardVolume / 100.);
    }
    const PlaybackSettings current = playback();
    if (sentPlayback == current) return;
    const bool isOtherTake = !isSameTake(sentPlayback, current);
    if (isOtherTake) stopTake();
    sentPlayback = current;
    engine.setPlayback(current);
    if (isOtherTake) startTake();
}

PlaybackSettings GameManager::playback() const
{
    PlaybackSettings settings;
    settings.isPlaying = isMIDIPlaying;
    settings.mode = gameMode == REVIEW ? int(PlaybackSettings::Listen) : gameMode;
    settings.track = selectedTrack;
    settings.speed = RTFactor;
    settings.transpose = shownTranspose();
    settings.isLoopOn = isIntervalOn;
    settings.loopBegin = intInitTime;
    settings.loopEnd = intFinalTime;
    settings.pause = options.timeB4Restart;
    settings.separateChannels = isSynthUsed() || options.separateChannels();
    settings.volume = userVolumeMultiplier;
    settings.hasDevice = isMIDIDeviceReady;
    settings.isMetronomeOn = isMetronomeOn;
    settings.metronomeVolume = options.metronomeVolume / 100.;
    return settings;
}

//ALSA adds the "client:port" numbers at the end of the names, and they change from one launch to another.
QString GameManager::portNameWithoutNumber(QString name)
{
    static const QRegularExpression number(" \\d+:\\d+$");
    return name.remove(number);
}

template <class Port> static QStringList portNames(Port &port)
{
    QStringList names;
    for (unsigned int i = 0; i < port.getPortCount(); i++)
    {
        try {
            names << QString::fromStdString(port.getPortName(i));
        }
        catch ( RtMidiError & ) {
            names << QString();
        }
    }
    return names;
}

QStringList GameManager::inputPorts() const { return portNames(*midiin); }

QStringList GameManager::outputPorts()
{
    QStringList names;
    engine.sync([&]() { names = portNames(*midiOutput->port); });
    return names;
}

//returns -1 if the port is not found
static int findPort(const QStringList &names, const QString &wantedName)
{
    if (wantedName.isEmpty()) return -1;
    //the exact name first : two identical devices only differ by their number
    for (int i = 0; i < names.size(); i++) if (!names[i].compare(wantedName, Qt::CaseInsensitive)) return i;
    for (int i = 0; i < names.size(); i++) if (!GameManager::portNameWithoutNumber(names[i]).compare(GameManager::portNameWithoutNumber(wantedName), Qt::CaseInsensitive)) return i;
    return -1;
}

//first port of a real device, -1 if there is none
//"Midi Through" (Linux) only sends back what it receives, the "RtMidi" ports are ours, and the synthesizer of Windows is late
static int defaultPort(const QStringList &names)
{
    for (int i = 0; i < names.size(); i++)
        if (!names[i].contains("Midi Through") && !names[i].contains("RtMidi") && !names[i].contains("Microsoft GS Wavetable")) return i;
    return -1;
}

bool GameManager::connectRTMIDIatStart()
{
    const int inId = findPort(inputPorts(), options.MIDIinPortName);
    const int outId = options.MIDIoutPortName == SYNTH_NAME ? SYNTH_PORT : findPort(outputPorts(), options.MIDIoutPortName);

    //exit if no correspoding port has been found :
    if (options.MIDIinPortName.isEmpty() && options.MIDIoutPortName.isEmpty()) return false;
    if (inId == -1 && !options.MIDIinPortName.isEmpty()) return false;
    if (outId == -1 && !options.MIDIoutPortName.isEmpty()) return false;

    return connectRTMIDIobjects2ports(inId,outId);
}

void GameManager::connectRTMIDIToDefault(){
    // the built-in sound is only used if there is nothing else. It is not remembered: a keyboard may be plugged in the next time
    int outId = options.MIDIoutPortName == SYNTH_NAME ? -1 : defaultPort(outputPorts());
    const bool isDevice = outId != -1;
    if (!isDevice) outId = SYNTH_PORT;
    connectRTMIDIobjects2ports(defaultPort(inputPorts()), outId,
                               isDevice && options.MIDIinPortName.isEmpty() && options.MIDIoutPortName.isEmpty());
}

//"remember" : false if the user did not choose these ports, to find the saved ones the next time they are plugged in
bool GameManager::connectRTMIDIobjects2ports(int inId, int outId, bool remember)
{
    bool inFail = false;
    bool outFail = false;
    silence(); //on the previous device
    engine.releaseForwarded();
    //the "note off" of the keys held on the previous keyboard will not be received
    heldKeys.clear();
    currPressedNotes.clear();
    wrongNotes.clear();
    //RtMidi ignores openPort if a port is already open
    if (midiin->isPortOpen()) midiin->closePort();
    try {
        if (inId >= 0) midiin->openPort(inId);
    }
    catch ( RtMidiError &error ) {
      error.printMessage();
      inFail = true;
    }
    bool isOutputOpen = false;
    QString outName;
    engine.sync([&]() {
        RtMidiOut &port = *midiOutput->port;
        if (port.isPortOpen()) port.closePort();
        try {
            if (outId >= 0) port.openPort(outId);
        }
        catch ( RtMidiError &error ) {
          error.printMessage();
          outFail = true;
        }
        isOutputOpen = port.isPortOpen();
        if (isOutputOpen) outName = QString::fromStdString(port.getPortName(outId));
    });
    if (outId == SYNTH_PORT) outName = SYNTH_NAME;

    //one port is enough : an output to listen to the songs, or an input to play them
    isMIDIDeviceReady = midiin->isPortOpen() || isOutputOpen || outId == SYNTH_PORT;

    if (outFail){
        notify(QObject::tr("Unable to connect to this MIDI output. Please choose another device."));
    }
    else if (inFail) {
        notify(QObject::tr("Unable to connect to this MIDI keyboard. Please choose another device."));
    }
    midiInName = midiin->isPortOpen() ? QString::fromStdString(midiin->getPortName(inId)) : QString();
    midiOutName = outName;
    openSynth();
    engine.setOutput(isSynthUsed() ? static_cast<SoundOutput *>(&synth) : midiOutput.get());
    if (!isSynthUsed()) synth.close();
    sendSettings();
    engine.forgetDevice();
    if (inFail||outFail) return false; //don't update the config and display error msg

    if (!remember) return true;

    // update config if needed
    if (portNameWithoutNumber(options.MIDIinPortName).compare(portNameWithoutNumber(midiInName), Qt::CaseInsensitive)
        || portNameWithoutNumber(options.MIDIoutPortName).compare(portNameWithoutNumber(midiOutName), Qt::CaseInsensitive)) options.isConfigModified = true;
    options.MIDIinPortName = midiInName;
    options.MIDIoutPortName = midiOutName;

    return true;
}

void GameManager::openSynth()
{
    if (!isSynthUsed()) return;
    SynthOutput::Settings settings;
    settings.bank = SoundBanks::mainBank().toStdString();
    settings.topBank = SoundBanks::path(options.soundBank).toStdString();
    settings.bufferSize = options.soundBuffer;
    settings.reverb = options.reverb;
    synth.open(settings);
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
//so that they can always be used.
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
    midiin->setCallback([](double, std::vector<unsigned char> *message, void *engine) {
        static_cast<MidiEngine *>(engine)->receive(message->data(), message->size());
    }, &engine);

    // RtMidiOut constructor
    engine.sync([&]() {
        try {
          midiOutput = std::make_unique<MidiPortOutput>(systemMIDIApi());
        }
        catch ( RtMidiError &error ) {
          error.printMessage();
          midiOutput = std::make_unique<MidiPortOutput>(RtMidi::RTMIDI_DUMMY);
          success = false;
        }
    });
    engine.setOutput(midiOutput.get());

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
    beats.clear();

    struct Signature { double length; int beats, clicks; }; //length of a measure in ticks
    std::map<int, Signature> signatures; //by tick
    std::set<int> noteTicks;
    for (int i = 0; i < midifile.getTrackCount(); i++)
    {
        for (int j = 0; j < midifile[i].getEventCount(); j++)
        {
            const smf::MidiEvent &event = midifile[i][j];
            if (event.isNoteOn()) noteTicks.insert(event.tick);
            if (!event.isTimeSignature() || event.size() < 5 || event[3] == 0 || event[4] >= 8) continue;
            const bool isCompound = event[4] >= 3 && event[3] > 3 && event[3] % 3 == 0; //6/8 is counted as 2 beats, but 3/8 as 3
            signatures[event.tick] = {4. * midifile.getTicksPerQuarterNote() * event[3] / (1 << event[4]), event[3], isCompound ? event[3] / 3 : event[3]};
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
        if (length < 1) { measures.clear(); beats.clear(); return; }

        //a single measure shorter than the following ones is a pickup, numbered 0 in the scores
        if (signature == signatures.begin() && next != signatures.end() && end - signature->first <= length && length < next->second.length) number = 0;

        for (int i = 0; signature->first + i * length < end; i++)
        {
            const double tick = signature->first + i * length;
            const bool isPickup = number == 0;
            measures.push_back({midifile.getTimeInSeconds((int)std::lround(tick)), number++, signature->second.beats});
            for (int beat = 0; beat < signature->second.clicks; beat++)
            {
                const double beatTick = tick + beat * length / signature->second.clicks;
                if (next != signatures.end() && beatTick > end - 1) break; //the signature changes before the end of the measure
                const double time = midifile.getTimeInSeconds((int)std::lround(beatTick));
                if (time < 0) break; //after the end of the file
                beats.push_back({time, beat == 0 && !isPickup});
            }
            const auto note = noteTicks.lower_bound((int)std::ceil(tick - tolerance));
            if (note != noteTicks.end() && *note <= tick + tolerance) measuresOnANote++;
        }
    }

    //when a song is recorded without a metronome, the signature is only the default one of the software
    if (measuresOnANote < 0.7 * measures.size())
    {
        measures.clear();
        beats.clear();
    }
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
    stopTake();
    reviewed = nullptr;
    reviewNumber++;
    session = Session();

    //read selected MIDI file and deal with error
    //error should never happen since all files in library have already been opened by midifile but you never know.
    const bool success = readMIDIFile(midifile, path);
    songNotes = std::make_shared<SongNotes>();
    review = nullptr; //its indexes are the ones of the previous notes
    if ( !success )
    {
        engine.setSong(std::make_shared<PlayableSong>(), songTime, ++jump);
        notify(QObject::tr("Unable to read this file."));
            return;
    }

    //change the selected file to VALID since it is read by the midifile reader :
    isMidiSelectedFileValid = true;
    session = {Sessions::fingerprint(path), QFileInfo(path).completeBaseName(), QDateTime::currentDateTime(), {}};

    midifile.doTimeAnalysis(); //get time in second for all events
    midifile.linkNotePairs(); //get note durations
    songNotes = readNotes(midifile);

    songDuration = durationInSeconds(midifile);

    findMeasures();

    //reset game variables
    delayTime = 0;
    successNoteCount=0;
    errorNoteCount=0;
    missedNoteCount=0;
    currPressedNotes.clear();
    songTime = - options.timeB4Restart/2.0;
    selectedTrack = 0;
    engine.setSong(playableSong(), songTime, ++jump);
    startTake();
}

std::shared_ptr<const PlayableSong> GameManager::playableSong()
{
    auto song = std::make_shared<PlayableSong>();
    song->duration = songDuration;
    song->beats = beats;
    for (int i = 0; i < midifile.getTrackCount(); i++)
    {
        for (int j = 0; j < midifile[i].getEventCount(); j++)
        {
            const smf::MidiEvent &event = midifile[i][j];
            if (event.empty() || event[0] == 255) continue; //meta events are not for the synthesizer (255 would even reset it)
            song->events.push_back({event.seconds, i, std::vector<std::uint8_t>(event.begin(), event.end())});
        }
    }
    std::stable_sort(song->events.begin(), song->events.end(), [](const auto &a, const auto &b) { return a.seconds < b.seconds; });
    return song;
}

void GameManager::update()
{
    // qDebug() << "in manager update";

    sendSettings();

    // Whatever the state, read MIDI IN.
    // it update currPressedNotes which allow to display the pressed keys
    readMIDIin();
    worker.applyResults();
    if (gameMode != REVIEW) review = nullptr;

    const double elapsed = qtime.nsecsElapsed()/1e9; //not in ms : at 250Hz, the truncation slows the song down
    qtime.restart();
    advance(elapsed);
}

//where the song is for the engine, except in Learn mode
void GameManager::readPosition()
{
    const SongPosition position = readRecording();
    if (position.jump != jump) return; //the engine did not read the last jump yet
    songTime = position.at(engine.hasThread() ? now() : engineTime);
    if (restarts != position.restarts) songRestarted();
    restarts = position.restarts;
    recorder.follow(position, songTime);
    reviewTakes();
}

// ---- Recording of the player ----

//the position is read first: what was received before it must be recorded before following it
SongPosition GameManager::readRecording()
{
    const SongPosition position = engine.position();
    for (const NoteEvent &event : engine.takeRecording()) recorder.add(event);
    return position;
}

void GameManager::startTake()
{
    const bool isOn = sentPlayback.mode == PlaybackSettings::Play && !songNotes->empty();
    engine.setRecording(isOn);
    if (isOn) recorder.start(songNotes, songDuration, sentPlayback, jump, songTime);
}

void GameManager::stopTake()
{
    if (!recorder.isOn()) return;
    readRecording();
    recorder.stop(songTime);
    reviewTakes();
}

static std::shared_ptr<const ReviewedTake> compare(const RecordedTake &recorded, const std::vector<Measure> &measures)
{
    std::vector<ReviewSummary::Bar> bars;
    for (const Measure &measure : measures) bars.push_back({measure.time, measure.number});
    const SharedReview review = reviewTake(recorded.take);
    return std::make_shared<const ReviewedTake>(ReviewedTake{recorded.take, recorded.reason, review, summarize(recorded.take, *review, bars)});
}

void GameManager::reviewTakes()
{
    std::vector<RecordedTake> finished = recorder.takeFinished();
    if (finished.empty()) return;
    for (const RecordedTake &recorded : finished)
    {
        session.takes.push_back(recorded.take);
        worker.add([this, recorded, measures = measures, number = reviewNumber]() -> Worker::Result {
            const auto take = compare(recorded, measures);
            return [this, take, number]() {
                if (number != reviewNumber) return;
                reviewed = take;
                showReview();
                takeReviewed();
            };
        });
    }
    worker.add([this, session = session]() -> Worker::Result {
        if (Sessions::save(session)) return {};
        return [this]() {
            if (!saveFailed) notifyAboutSessions(QObject::tr("Unable to save what you play in %1").arg(QDir::toNativeSeparators(Sessions::folder())));
            saveFailed = true;
        };
    });
}

void GameManager::startReview()
{
    isMIDIPlaying = false;
    gameMode = REVIEW;
    silence(); //ends the take: its review will come soon
    showReview();
}

void GameManager::showTake(std::shared_ptr<const ReviewedTake> take)
{
    if (!take || take->take.notes != songNotes) return;
    reviewNumber++;
    reviewed = take;
    showReview();
}

void GameManager::showReview()
{
    if (gameMode != REVIEW || !reviewed) review = nullptr;
    else if (isOffsetRemoved && !std::isnan(reviewed->summary.offset)) review = removeOffset(*reviewed->review, reviewed->summary.offset);
    else review = reviewed->review;
}

int GameManager::shownTranspose() const { return gameMode == REVIEW && reviewed ? reviewed->take.transpose : transpose; }

int GameManager::shownTrack() const
{
    if (gameMode != REVIEW || !reviewed) return selectedTrack;
    return reviewed->take.track != -1 ? reviewed->take.track + 1 : reviewedTrack;
}

void GameManager::reviewPreviousSession()
{
    if (reviewed || session.song.isEmpty()) return;
    //if the worker is comparing a take of this song, its review comes first, and this one is ignored
    worker.add([this, song = session.song, notes = songNotes, measures = measures, number = reviewNumber]() -> Worker::Result {
        std::shared_ptr<const ReviewedTake> take;
        QStringList damaged;
        for (const QString &file : Sessions::files(song))
        {
            const std::optional<Session> previous = Sessions::load(file, notes);
            if (!previous) damaged << QFileInfo(file).fileName();
            else if (!previous->takes.empty())
            {
                take = compare({previous->takes.back(), TakeEnd::Stopped}, measures);
                break;
            }
        }
        return [this, take, damaged, number]() {
            for (const QString &name : damaged) notifyAboutSessions(QObject::tr("This saved session is damaged, it was ignored: %1").arg(name));
            if (!take || reviewed || number != reviewNumber) return;
            reviewed = take;
            showReview();
            takeReviewed();
        };
    });
}

void GameManager::waitForReviews() { worker.wait(); }

void GameManager::songRestarted()
{
    delayTime = 0;
    successNoteCount = 0;
    errorNoteCount = 0;
    missedNoteCount = 0;
    currPressedNotes.clear();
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

//play the next "elapsed" seconds (real time, before applying the speed factor)
void GameManager::advance(double elapsed)
{
    sendSettings();
    if (gameMode == 1 && isMIDIPlaying) learn(elapsed);
    if (!engine.hasThread())
    {
        engineTime += std::llround(elapsed*1e9);
        engine.step(engineTime);
    }
    if (gameMode != 1) readPosition();
}

//Learn mode : the song waits for the player, so the engine only goes as far as it is told
void GameManager::learn(double elapsed)
{
    learnClock += elapsed;
    //compute the expected time = future time if no mistakes
    const double expectedSongTime = songTime + elapsed*RTFactor;

    //the song goes on if each note of this time step has its own key press
    std::set<int> notesToPlay;
    for (const auto &note : notesToLearn(songTime, expectedSongTime)) notesToPlay.insert(note.second);
    bool increaseTime = true;
    for (int note : notesToPlay) if (!hasPress(note)) increaseTime = false;

    if (increaseTime)
    {
        for (int note : notesToPlay)
        {
            keyPresses[note].erase(keyPresses[note].begin());
            lastLearned[note] = songTime;
        }
        songTime = expectedSongTime;
    }
    engine.advanceTo(songTime);

    const double restarted = sentPlayback.restarted(songDuration, songTime);
    if (restarted == songTime) return;
    const bool isOver = restarted < songTime;
    seek(restarted);
    if (isOver) songRestarted();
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

//The channel depends on the settings of the keyboard. A keyboard that plays two sounds at once
//can send each key on two channels : this is only one key press.
void GameManager::keyPressed(int channel, int note, Time time)
{
    const Time maxDelay = 20'000'000;
    const auto last = lastKeyPresses.find(note);
    const bool isSameKey = last != lastKeyPresses.end() && last->second.first != channel && time - last->second.second <= maxDelay;
    heldKeys.insert({note, channel});
    currPressedNotes.insert(note);
    if (isSameKey) return;
    lastKeyPresses[note] = {channel, time};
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

//what the engine received since the last call
void GameManager::readMIDIin()
{
    for (const NoteEvent &event : engine.takeEvents())
    {
        const std::uint8_t *message = event.message.data;
        const int status = message[0] & 0xf0, channel = message[0] & 0x0f;
        if (event.message.size < 3 || channel == PERCUSSION) continue; //the automatic rhythms of some keyboards are not played by the user
        //some keyboards send a "note on" with a null velocity instead of a "note off"
        if (status == 0x80 || (status == 0x90 && message[2] == 0)) keyReleased(channel, message[1]);
        else if (status == 0x90 && !event.isEcho) keyPressed(channel, message[1], event.time);
    }
}

//stop the notes started by the song
void GameManager::silence()
{
    sendSettings();
    engine.silence();

    //Learn mode : what was pressed before the jump does not count after it
    keyPresses.clear();
    lastLearned.clear();
    wrongNotes.clear();
}

void GameManager::seek(double time)
{
    silence();
    stopTake();
    songTime = time;
    engine.jumpTo(time, ++jump);
    startTake();
}

void GameManager::sendStopMessage()
{
    silence();
    engine.silenceOutput();
}
