#include "gamemanager.h"

#include "QMessageBox"
#include <QDebug>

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
    for (int i = 0; i < 16; i++)
    {
        lastMIDIVolume[i] = 64;
    }
}

GameManager::~GameManager()
{
    //Clean up RTMIDI
    delete midiin;
    delete midiout;
}

void GameManager::connectRTMIDIatStart()
{
    unsigned int nInPorts = midiin->getPortCount();
    int inId = -1;
    for (  uint i=0;  i <nInPorts; i++ ) {
          try {
              std::string portName = midiin->getPortName(i);
              if (!QString::compare(options.MIDIinPortName, QString::fromStdString(portName), Qt::CaseInsensitive ))
              {
                  inId = i;
                  break;
              }

        }
              catch ( RtMidiError &error ) {
              }
    }
    unsigned int nOutPorts = midiout->getPortCount();
    int outId = -1;
    for ( unsigned int i=0; i<nOutPorts; i++ )
    {
        try {
            std::string portName = midiout->getPortName(i);
            if (!QString::compare(options.MIDIoutPortName, QString::fromStdString(portName), Qt::CaseInsensitive ))
            {
                outId = i;
                break;
            }
        }
        catch ( RtMidiError &error ) {
        }
    }

    //exit if no correspoding port has been found :
    if (inId == -1 || outId == -1) return;

    //connect the RTmidi objects to the channel stored in the options; exit if there is a problem
    if (!connectRTMIDIobjects2ports(inId,outId)) return;

    isMIDIDeviceReady = true;
}

void GameManager::connectRTMIDIToDefault(){
    // if we have at least an output MIDI port, connect to it.
    // else display a message box
    if (unsigned int nOutPorts = midiout->getPortCount() == 0) {
        QMessageBox Msgbox;
        Msgbox.setWindowTitle("No MIDI port detected");
        Msgbox.setTextFormat(Qt::RichText);
        Msgbox.setText("<center>We were unable to find a MIDI device. Please connect your MIDI devices or try to reconnect it.<br>"
                         "Feel free to ask for help by opening a <a href=\"https://github.com/ttdm/symphonium/issue\">github issue</a>.</center>");
        Msgbox.exec();
        return;
    }
        connectRTMIDIobjects2ports(0,0);
}

bool GameManager::connectRTMIDIobjects2ports(uint inId, uint outId)
{
    bool inFail = false;
    bool outFail = false;
    try {
        midiin->openPort(inId);
    }
    catch ( RtMidiError &error ) {
      error.printMessage();
      inFail = true;
    }
    try {
        midiout->openPort(outId);
    }
    catch ( RtMidiError &error ) {
      error.printMessage();
      outFail = true;
    }

    if (outFail){
        QMessageBox Msgbox;
        Msgbox.setWindowTitle("Error while connecting to the selected MIDI devices");
        Msgbox.setTextFormat(Qt::RichText);
        Msgbox.setText("<center>Error while connecting to the selected devices. Please try to connect to another MIDI device.<br>"
                         "Feel free to ask for help by opening a <a href=\"https://github.com/ttdm/symphonium/issue\">github issue</a>.</center>");
        Msgbox.exec();
    }
    else if (inFail) {
        QMessageBox Msgbox;
        Msgbox.setWindowTitle("Connexion to an output MIDI device only");
        Msgbox.setTextFormat(Qt::RichText);
        Msgbox.setText("<center>You are connected to an output MIDI device only.<br>"
                         "This means that you can watch the MIDIFiles and to listen to them but you wont be able to play them.<br><br>"
                         "Feel free to ask for help by opening a <a href=\"https://github.com/ttdm/symphonium/issue\">github issue</a>.</center>");
        Msgbox.exec();
    }
    if (inFail||outFail) return false; //don't update the config and display error msg

    // update config if needed
    if ( QString::compare(options.MIDIinPortName, QString::fromStdString(midiin->getPortName(inId)), Qt::CaseInsensitive) )
    {
        options.MIDIinPortName = QString::fromStdString(midiin->getPortName(inId));
        options.isConfigModified = true;
    }
    if ( QString::compare(options.MIDIoutPortName, QString::fromStdString(midiout->getPortName(outId)), Qt::CaseInsensitive) )
    {
        options.MIDIoutPortName = QString::fromStdString(midiout->getPortName(outId));
        options.isConfigModified = true;
    }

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

void GameManager::selectMIDIFile(QString path)
{
    //read selected MIDI file and deal with error
    //error should never happen since all files in library have already been opened by midifile but you never know.
    midifile.read(path.toStdString());
    if ( !midifile.status() )
    {
        QMessageBox Msgbox;
          Msgbox.setText("Error while reading the selected MIDI file.");
            Msgbox.exec();
            return;
    }

    //change the selected file to VALID since it is read by the midifile reader :
    isMidiSelectedFileValid = true;

    midifile.doTimeAnalysis(); //get time in second for all events
    midifile.linkNotePairs(); //get note durations

    double totalTime = 0.0;
    for (int i = 0; i < midifile.getTrackCount() ; i++ )
    {
        for (int j = 0; j <midifile[i].getEventCount() ; j++ )
        {
            if (!midifile[i][j].isNoteOn() && !midifile[i][j].isNoteOff() )  continue;
                if (midifile.getTimeInSeconds(i,j) > totalTime)  totalTime = midifile.getTimeInSeconds(i,j);
        }
    }
    songDuration = totalTime; //note : this is way longer than just checking for the last event of each track;
    // but quite often this last event is irrelevant and the midi file is way longer than the last note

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

        //set the volume back to Default * user defined volume choice.
        std::vector<unsigned char> message(3);
        message[1] = 7;
        message[2] = std::min(int(64*userVolumeMultiplier), 127); //64 = default volume (according to MIDI documentation)
        for (unsigned char i = 176; i <= 191; i++)
        try {
            message[0] = i;
            midiout->sendMessage( &message );
        } catch (...) {
            qDebug() << "error while sending volume message to channel "  << i;
        }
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

//play the next "elapsed" seconds (real time, before applying the speed factor)
void GameManager::advance(double elapsed)
{

    if (gameMode==0) // listen
    {
       prevsongTime = songTime;
       songTime += elapsed*RTFactor;
       for (int i = 0; i <midifile.getTrackCount(); i ++)
       {
           if ( selectedTrack != 0 && selectedTrack - 1 != i) continue;
            for (int j = 0; j < midifile[i].getEventCount(); j++ )
            {
                if (midifile[i][j].seconds > prevsongTime && midifile[i][j].seconds <= songTime )
                {
                    if(midifile[i][j].getP0()==255) continue; // reset MIDI controllers messages should be ignored!
                                                             // we already reset the controllers once at each MIDI file selection
                    if(midifile[i][j].getP0()==-1) continue; //empty msg
                    if(midifile[i][j].getP1()==-1)// no arguement midi message
                    {
                        std::vector<unsigned char> message(1);
                        message[0] = midifile[i][j].getP0();
                        try {
                            midiout->sendMessage( &message );
                        } catch (...) {
                            qDebug() << "error while sending 1 MIDI msg";
                        }
                    }
                    else if (midifile[i][j].getP2()==-1)// 1 arguement midi message
                    {
                        std::vector<unsigned char> message(2);
                        message[0] = midifile[i][j].getP0();
                        message[1] = midifile[i][j].getP1();
                        try {
                            midiout->sendMessage( &message );
                        } catch (...) {
                            qDebug() << "error while sending 1 MIDI msg";
                        }
                    }
                    else if (midifile[i][j].isNoteOn())
                    {
                        unsigned char currNote = midifile[i][j].getP1();
                        unsigned char velNote = midifile[i][j].getP2();
                        std::vector<unsigned char> message(3);
                        // Note On: 144, note, vel
                        message[0] = 144;
                        message[1] = currNote + transpose;
                        message[2] = velNote;
                        try {
                            midiout->sendMessage( &message );
                        } catch (...) {
                            qDebug() << "error while sending 1 MIDI msg";
                        }
                    }
                    else if (midifile[i][j].isNoteOff())
                    {
                        unsigned char currNote = midifile[i][j].getP1();
                        unsigned char smthNote = midifile[i][j].getP2();
                        std::vector<unsigned char> message(3);
                        // Note Off: 128, note, ??vel??
                        message[0] = 128;
                        message[1] = currNote + transpose;
                        message[2] = smthNote;
                        try {
                            midiout->sendMessage( &message );
                        } catch (...) {
                            qDebug() << "error while sending 1 MIDI msg";
                        }
                    }
                    else if (midifile[i][j].getP3()==-1)// other types of 2 arguement midi message
                    {
                        std::vector<unsigned char> message(3);
                        message[0] = midifile[i][j].getP0();
                        message[1] = midifile[i][j].getP1();
                        message[2] = midifile[i][j].getP2();
                        //if the message is about the volume; modify it using the user specified parameter
                        if (midifile[i][j].getP0() >= 176 && midifile[i][j].getP0() <= 191 && midifile[i][j].getP1() == 7 )
                        {
                            const int channel = midifile[i][j].getP0() & 0x0f;
                            lastMIDIVolume[channel] = midifile[i][j].getP2();
                            message[2] = std::min(int(lastMIDIVolume[channel]*userVolumeMultiplier),127); //127 is max acc to doc.
                        }
                        try {
                            midiout->sendMessage( &message );
                        } catch (...) {
                            qDebug() << "error while sending 1 MIDI msg";
                        }
                    }
                    else
                    {
                        std::vector<unsigned char> message(4);
                        message[0] = midifile[i][j].getP0();
                        message[1] = midifile[i][j].getP1();
                        message[2] = midifile[i][j].getP2();
                        message[3] = midifile[i][j].getP3();
                        try {
                            midiout->sendMessage( &message );
                        } catch (...) {
                            qDebug() << "error while sending 1 MIDI msg";
                        }
                    }
                }
            }
       }
   }

   //play MIDI OUT and compare MIDI IN to midifile.
   if (gameMode == 1) // Learn
   {
        //compute the expected time = future time if no mistakes
        double expectedSongTime = songTime + elapsed*RTFactor;
        bool increaseTime = true;

        //List all keys that should have been pressed during this time and update the midifile set
        for (int i = 0; i <midifile.getTrackCount(); i ++) //for all the midifile
        {
             for (int j = 0; j < midifile[i].getEventCount(); j++ )
             {
                 if ( selectedTrack == 0 || selectedTrack - 1 == i) //for the active track(s)
                 {
                     if (midifile[i][j].seconds > songTime && midifile[i][j].seconds <= expectedSongTime ) //at good time
                     {
                         if (midifile[i][j].isNoteOn())
                         {
                             unsigned char currNote = midifile[i][j].getP1() + transpose;
                             if (currPressedNotes.find(currNote) == currPressedNotes.end()) increaseTime = false;
                         }
                     }
                 }
             }
        }

        //add a delay 50ms delay before deleting notes on the midifile set =>
        //check for false note by verifying that the union of both set is the same size of the midifile set.
        //check that all new notes are played by verifying that each of them are in the currPressedNotes set
        //we are at 250Hz, we arent at less than a ms; so increase time only if both tests are ok. If not,

        if (increaseTime)
        {
            prevsongTime = songTime;
            songTime += elapsed*RTFactor;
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

   //play notes of other tracks in GameMode 1 and 2
   if ( gameMode == 1 || gameMode == 2)
   {
        for (int i = 0; i <midifile.getTrackCount(); i ++)
        {
            for (int j = 0; j < midifile[i].getEventCount(); j++ )
            {
                if ( selectedTrack != 0 && selectedTrack - 1 != i) //automatically play all notes of the non-active tracks
                {
                    if (midifile[i][j].seconds > prevsongTime && midifile[i][j].seconds <= songTime )
                    {
                        if (midifile[i][j].isNoteOn())
                        {
                            unsigned char currNote = midifile[i][j].getP1();
                            unsigned char velNote = midifile[i][j].getP2();
                            std::vector<unsigned char> message(3);
                            // Note On: 144, note, vel
                            message[0] = 144;
                            message[1] = currNote + transpose;
                            message[2] = velNote;
                            try {
                                midiout->sendMessage( &message );
                            } catch (...) {
                                qDebug() << "error while sending 1 MIDI msg";
                            }
                        }
                        if (midifile[i][j].isNoteOff())
                        {
                            unsigned char currNote = midifile[i][j].getP1();
                            unsigned char smthNote = midifile[i][j].getP2();
                            std::vector<unsigned char> message(3);
                            // Note Off: 128, note, ??vel??
                            message[0] = 128;
                            message[1] = currNote + transpose;
                            message[2] = smthNote;
                            try {
                                midiout->sendMessage( &message );
                            } catch (...) {
                                qDebug() << "error while sending 1 MIDI msg";
                            }
                        }
                    }
                }
            }
        }
   }

   //same time limit for all modes; only time increase may change.
   if (songTime > songDuration + options.timeB4Restart/2.0)
   {
       songTime = - options.timeB4Restart/2.0;
       delayTime = 0;
       successNoteCount=0;
       errorNoteCount=0;
       missedNoteCount=0;
       currPressedNotes.clear();
   }
   if (isIntervalOn && songTime > intFinalTime + options.timeB4Restart/2.0) //when we finish the song :
   {
       songTime = intInitTime - options.timeB4Restart/2.0;
       delayTime = 0;
       successNoteCount=0;
       errorNoteCount=0;
       missedNoteCount=0;
       currPressedNotes.clear();
   }
   if (isIntervalOn && songTime > intFinalTime ) return; //don't play any note in that case
   if (isIntervalOn && songTime < intInitTime - options.timeB4Restart/2.0) songTime = intInitTime - options.timeB4Restart/2.0;
   if (isIntervalOn && songTime < intInitTime ) return; //don't play any note in that case
}


void GameManager::setVolume()
{
    if (isMIDIDeviceReady)
    {
        std::vector<unsigned char> message(3);
        message[1] = 7; //indicates that the contorl paramater changed is the volume.
        for (int i = 0; i <= 15; i++)
        try {
            message[0] = 176+i; //change a control parameter in the corresponding channel
            message[2] = std::min(int(lastMIDIVolume[i]*userVolumeMultiplier),127); //set volume; 127 is max acc to doc.
            midiout->sendMessage( &message );
        } catch (...) {
            qDebug() << "error while sending volume message to channel "  << i;
        }
    }
}

void GameManager::readMIDIin(){
    std::vector<unsigned char> oneInput;
    midiin->getMessage(&oneInput);
    while (oneInput.size() != 0)  //which means that we have a MIDI message to decrypt
    {
        if (restreamMIDIIn) midiout->sendMessage(&oneInput); //XXX to watch, maybe better to only stream 144 and 128 event types (note in note off).
        if ( (int)oneInput.at(0) == 144 )
        {
            if ( (int)oneInput.at(2)>0)
            {
                currPressedNotes.insert((int)oneInput.at(1));
            }
            else //weirdly, on my keyboard; when releasing a key, instead of a msg : 128 X X; i get a 144 key 0;
                //implementing both behavior, in case this varies between keyboards and/or OSs
            {
                currPressedNotes.erase((int)oneInput.at(1)); //may be absent : the set is cleared when the song restarts
            }
        }
        if ( (int)oneInput.at(0) == 128 )
        {
            currPressedNotes.erase((int)oneInput.at(1));
        }
        midiin->getMessage(&oneInput);
    }
}

void GameManager::sendStopMessage()
{
    std::vector<unsigned char> message(3);
    message[0] = 176;
    message[1] = 123;
    message[2] = 0;
    try {
        midiout->sendMessage( &message );
    } catch (...) {
        qDebug() << "error while sending all notes off command" ;
    }
}
