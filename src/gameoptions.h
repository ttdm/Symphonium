// Handle all the options that can be setup by a user for multiple sessions throught QSettings.

#ifndef GAMEOPTIONS_H
#define GAMEOPTIONS_H

#include <QSettings>
#include <QVector>
#include <QDir>
#include <QStringList>
#include <QByteArray>
#include <QColor>

#include <optional>

#include "neckstyle.h"

class GameOptions
{
public:
    GameOptions();
    void resetColors();
    //all stuff linked to the config file.
    bool isConfigModified; //true if something has to be saved
    bool isConfigModifiedSinceLastDisplay; //true means that all the display options will be updated (and not just a few dynamic ones)
    QString settingsFileName;

    //MIDI library handling
    QVector<QDir> dirLibrary;
    QVector<QString> fileLibrary;
    QStringList hiddenFiles; //removed from the library by the user, although their folder is in it
    bool loadConfig();
    bool saveConfig();
    void importOldConfig();

    //midi port names
    QString MIDIinPortName, MIDIoutPortName; //the output can also be GameManager::SYNTH_NAME

    //built-in sound
    QString soundBank; //id of a SoundBank, or path of a file. Empty for the one of the application
    int soundBuffer = 128; //in frames: the smaller it is, the sooner the notes are heard
    int reverb = 0; //in %

    //game parameters saved over time
    double timeB4Restart;//time before song restart
    double positiveTimeErrorAllowed; //delta delay allowed between midiin and midifile before considering a note missed;
    double negativeTimeErrorAllowed; //delta delay allowed between midiin and midifile before considering a note missed;

    QString instrument = "piano"; //id of an Instrument
    bool onlySongFrets = true; //do not show the frets that the song does not use

    NeckStyle neck; //chosen in the display studio

    bool showMeasures = true;
    bool showOctaves = true;

    int volume = 100; //in %
    int metronomeVolume = 100; //in %, on its own
    int transpose = 0; //in semitones
    double visibleTime = 5; //seconds of music displayed above the keyboard
    std::optional<bool> separateChannelsChoice; //empty until the user chooses : it depends on the instrument
    bool separateChannels() const; //send each instrument on its own MIDI channel, instead of the first one
    bool forwardKeyboard = false; //send the keys pressed to the MIDI output
    int keyboardVolume = 100; //in %, of these keys

    QString language; //like "fr", empty for the one of the system
    bool showLibrary = true;
    QByteArray windowGeometry;

    //colors
    bool useTrackColorForKeys = false; //for the keys pressed by the user, instead of keyboardNoteColor
    QColor keyboardNoteColor, backgroundColor;
    QVector<QColor> MIDINoteColors;


};

#endif // GAMEOPTIONS_H
