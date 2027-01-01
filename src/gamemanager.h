// Main, non related to UI and display, class.
// It handles reading MIDI real time and MIDI file; and define what the output display will be
// depending on the MIDI inputs and the user defined options.

#ifndef GAMEMANAGER_H
#define GAMEMANAGER_H

#include "MIDIFile/include/MidiFile.h"
#include "RTMIDI/RtMidi.h"

#include "gameoptions.h"
#include "midiengine.h"
#include "midiportoutput.h"
#include "reviewresult.h"
#include "songnotes.h"

#include <QElapsedTimer>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <vector>


struct Measure { double time; int number; int beats; }; //start of the measure, in seconds

class GameManager
{
public:
    GameManager();
    ~GameManager();

    void startEngine(); //without it, only advance() makes the MIDI engine go forward
    void sendSettings(); //to the MIDI engine, only what changed. Called by update()
    void update();
    void advance(double elapsed);
    bool connectRTMIDIatStart(); //false if the saved devices are not available
    void connectRTMIDIToDefault();
    bool createRTMIDIobjects();
    bool connectRTMIDIobjects2ports(int inId, int outId, bool remember = true); //-1 : none
    std::function<void(const QString &)> notify = [](const QString &) {}; //how to tell something to the user
    void applyOptions(); //volume, transposition... of the last session
    static double durationInSeconds(smf::MidiFile &midifile); //until the last note
    static int transposed(const smf::MidiEvent &event, int transpose); //pitch of a note
    static QString portNameWithoutNumber(QString name);
    QStringList inputPorts() const, outputPorts(); //an empty name if it cannot be read
    void setVolume();
    void readMIDIin();
    void sendStopMessage();
    void silence();

    smf::MidiFile midifile;// the midifile that's currently being displayed (and proably played!)
    //RT MIDI
    RtMidiIn  *midiin = nullptr;
    std::unique_ptr<MidiPortOutput> midiOutput; //only used by the engine
    MidiEngine engine; //after the output, to be destroyed before it
    bool isMIDIDeviceReady;
    int midiInPort, midiOutPort;
    QString midiInName, midiOutName; //of the connected devices, empty if there is none

    GameOptions options; //all game options that can be set up from config file.

    SharedNotes songNotes = std::make_shared<SongNotes>(); //of the midifile
    SharedReview review; //what the Review mode displays, about songNotes. Null outside of this mode
    std::vector<Measure> measures; //empty if the file does not give them, or if the notes do not follow them

    //Game live and moving variables
    double songTime = 0, prevsongTime = 0, songDuration = 0;

    //Game Live Parameters (reset when closing the app)
    bool isMidiSelectedFileValid;
    bool isMIDIPlaying;
    int gameMode; //0 : list to song, 1 : pratice song ; 2 : play song
    int selectedTrack; // which track will be taken into account when checking inputs vs midifile
    int handsInplay; //0 : left hand, 1 : right hand, 2 both
    double RTFactor; //factor that is used to
    double userVolumeMultiplier;
    unsigned char lastMIDIVolume[16];
    bool restreamMIDIIn;
    int transpose;


    //interval handling :
    bool isIntervalOn; //true if we play only a specific interval
    double intInitTime = 0, intFinalTime = 0; //interval initial and final time

    QString trackName(int track); //empty if the file does not give it
    bool trackHasNotes(int track);
    static bool readMIDIFile(smf::MidiFile &midifile, const QString &path);
    void selectMIDIFile(QString path);
    QElapsedTimer qtime;

    //Asses Playing
    double delayTime = 0;
    int successNoteCount = 0, errorNoteCount = 0, missedNoteCount = 0;
    std::set<int> currPressedNotes, midifileCurrNotes;

    //what the song is playing on the MIDI output
    std::set<std::pair<int,int>> soundingNotes; //channel, note
    std::set<int> pedalChannels;

    std::set<int> wrongNotes; //Learn mode : keys held that were not expected

private:
    //keys held by the user
    std::set<std::pair<int,int>> heldKeys; //note, channel
    std::map<int, std::pair<int,Time>> lastKeyPresses; //for each note, channel and time
    void keyPressed(int channel, int note, Time time);
    void keyReleased(int channel, int note);

    void findMeasures();
    int channelVolume(int channel) const; //of the song, multiplied by the one of the user
    void updateVolume();
    int sentVolume[16]; //what the device knows, -1 if nothing
    void send(const std::vector<unsigned char> &message);
    bool isForwarding = false; //what the engine knows
    Time engineTime = 0; //without its thread
    void sendEvent(const smf::MidiEvent &event);

    struct Instrument //of a channel, -1 if it was not chosen
    {
        int bankHigh = -1, bankLow = -1, program = -1;
        bool read(const std::vector<unsigned char> &message);
    };
    Instrument sentInstruments[16]; //what the device knows
    bool hasJumped = true; //since the last event was read
    std::set<int> songChannels; //used by the notes that the song plays by itself
    bool isPlayedByTheSong(int track) const;
    void restoreInstruments();
    void sendInstrument(int channel, const Instrument &instrument);
    bool isInInterval(double time) const;

    //Learn mode
    double learnClock = 0; //real time spent playing, in seconds
    std::map<int, std::vector<double>> keyPresses; //for each pitch, time of the key presses not used yet
    std::map<int, double> lastLearned; //for each pitch, song time of the last note played
    std::set<std::pair<double,int>> notesToLearn(double begin, double end);
    void learnKeyPressed(int note);
    bool hasPress(int note);
};

#endif // GAMEMANAGER_H
