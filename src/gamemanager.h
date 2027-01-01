// Main, non related to UI and display, class.
// It reads the MIDI file, gives it to the MIDI engine that plays it, and define what the output display will be
// depending on the MIDI inputs and the user defined options.

#ifndef GAMEMANAGER_H
#define GAMEMANAGER_H

#include "MIDIFile/include/MidiFile.h"
#include "RTMIDI/RtMidi.h"

#include "gameoptions.h"
#include "midiengine.h"
#include "midiportoutput.h"
#include "recorder.h"
#include "review.h"
#include "sessions.h"
#include "songnotes.h"
#include "synthoutput.h"
#include "worker.h"

#include <QElapsedTimer>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <vector>


struct Measure { double time; int number; int beats; }; //start of the measure, in seconds

//A take that was compared with the song
struct ReviewedTake
{
    Take take;
    TakeEnd reason;
    SharedReview review; //never null
    ReviewSummary summary;
};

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
    std::function<void(const QString &)> notify = [](const QString &) {}; //how to tell something about the devices to the user
    std::function<void(const QString &)> notifyAboutSessions = [](const QString &) {}; //the saved ones
    void applyOptions(); //volume, transposition... of the last session
    static double durationInSeconds(smf::MidiFile &midifile); //until the last note
    static int transposed(const smf::MidiEvent &event, int transpose); //pitch of a note
    static QString portNameWithoutNumber(QString name);
    QStringList inputPorts() const, outputPorts(); //an empty name if it cannot be read
    void readMIDIin();
    void sendStopMessage();
    void silence(); //stop the notes of the song, and give the settings to the engine before
    void seek(double time); //the only way to change songTime, the engine would not know it otherwise

    smf::MidiFile midifile;// the midifile that's currently being displayed (and proably played!)
    //RT MIDI
    RtMidiIn  *midiin = nullptr;
    std::unique_ptr<MidiPortOutput> midiOutput; //only used by the engine
    SynthOutput synth; //the other possible output: the sound of the application itself
    static constexpr int SYNTH_PORT = -2; //as outId
    static const QString SYNTH_NAME; //as midiOutName, and in the settings
    bool isSynthUsed() const { return midiOutName == SYNTH_NAME; }
    void openSynth(); //or give it the new options, if it is used
    bool hasKeyboard() const { return !midiInName.isEmpty(); } //needed by Learn and Play
    MidiEngine engine; //after the outputs, to be destroyed before them
    bool isMIDIDeviceReady;
    int midiInPort, midiOutPort;
    QString midiInName, midiOutName; //of the connected devices, empty if there is none

    GameOptions options; //all game options that can be set up from config file.

    SharedNotes songNotes = std::make_shared<SongNotes>(); //of the midifile
    SharedReview review; //what the Review mode displays, about songNotes. Null outside of this mode
    std::shared_ptr<const ReviewedTake> reviewed; //the last take of this song, null if there is none
    std::function<void()> takeReviewed = []() {}; //"reviewed" is a new one. Called by update()
    bool isReviewing() { return worker.isBusy(); } //"reviewed" will soon change
    void waitForReviews();
    //Review mode: the song can be listened to again, with the results on its notes
    static constexpr int REVIEW = 3; //gameMode
    void startReview();
    void showTake(std::shared_ptr<const ReviewedTake> take); //of this song, instead of the last one
    void showReview(); //after changing one of these
    bool isOffsetRemoved = false; //show the timings without the usual difference of the player
    bool isLevelReview = false; //show the volumes instead of the timings
    int reviewedTrack = 0; //the only one whose results are shown, 0 for all of them
    int shownTrack() const, shownTranspose() const; //those of the take in Review mode

    void reviewPreviousSession(); //the last take of the last time this song was played, if nothing was played since. Then "reviewed" may still be null
    std::vector<Measure> measures; //empty if the file does not give them, or if the notes do not follow them

    std::vector<PlayableSong::Beat> beats; //for the metronome, empty at the same time as the measures
    bool isMetronomeOn = false;

    //Game live and moving variables
    double songTime = 0, songDuration = 0; //songTime is only what has to be displayed, see seek()

    //Game Live Parameters (reset when closing the app)
    bool isMidiSelectedFileValid;
    bool isMIDIPlaying;
    int gameMode; //0 : list to song, 1 : pratice song ; 2 : play song ; 3 : review what was played
    int selectedTrack; // which track will be taken into account when checking inputs vs midifile
    int handsInplay; //0 : left hand, 1 : right hand, 2 both
    double RTFactor; //factor that is used to
    double userVolumeMultiplier;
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
    std::set<int> currPressedNotes;

    std::set<int> wrongNotes; //Learn mode : keys held that were not expected

private:
    //keys held by the user
    std::set<std::pair<int,int>> heldKeys; //note, channel
    std::map<int, std::pair<int,Time>> lastKeyPresses; //for each note, channel and time
    void keyPressed(int channel, int note, Time time);
    void keyReleased(int channel, int note);

    void findMeasures();
    bool isForwarding = false; //what the engine knows
    int sentKeyboardVolume = 100;
    Time engineTime = 0; //without its thread
    PlaybackSettings sentPlayback; //what the engine knows
    PlaybackSettings playback() const;
    std::shared_ptr<const PlayableSong> playableSong();
    int jump = 0, restarts = 0; //see SongPosition
    void readPosition();
    void songRestarted();

    //what is played in Play mode, for the review
    Recorder recorder;
    SongPosition readRecording();
    void startTake();
    void stopTake();
    void reviewTakes(); //those that are finished
    Session session; //everything that was played since the song was chosen
    bool saveFailed = false;
    int reviewNumber = 0; //the results asked before its last change are ignored
    Worker worker;

    bool isInInterval(double time) const;

    //Learn mode
    void learn(double elapsed);
    double learnClock = 0; //real time spent playing, in seconds
    std::map<int, std::vector<double>> keyPresses; //for each pitch, time of the key presses not used yet
    std::map<int, double> lastLearned; //for each pitch, song time of the last note played
    std::set<std::pair<double,int>> notesToLearn(double begin, double end);
    void learnKeyPressed(int note);
    bool hasPress(int note);
};

#endif // GAMEMANAGER_H
