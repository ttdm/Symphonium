#include "gameoptions.h"
#include "instrument.h"
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include <algorithm>

GameOptions::GameOptions()
{
    //setup default options for every game options.
    //later overrided by the config file is there is one
    //TO ADD : backGroundColor, NoteColor, keyboardWoMIDIsize ...
    isConfigModified = false;
    isConfigModifiedSinceLastDisplay = false;
    MIDIinPortName = "";
    MIDIoutPortName = "";
    timeB4Restart = 5.0;
    settingsFileName = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/symphonium/settings.ini";

    resetColors();
}

void GameOptions::resetColors()
{
    keyboardNoteColor = QColor(0x79, 0x1C, 0xF8);
    backgroundColor = QColor(40, 40, 40);
    //often : track 0 without notes, 1 for the right hand and 2 for the left hand
    MIDINoteColors.clear();
    for (const char *color : {"#4CAF50", "#318CE7", "#F5A623", "#26C6DA", "#E6D72A", "#F06EAA", "#9ACD32", "#C49A6C", "#1DE9B6"})
        MIDINoteColors << QColor(color);
}

//some digital pianos only play the first channel, but a bass with the sound of a piano makes no sense
bool GameOptions::separateChannels() const
{
    return separateChannelsChoice.value_or(Instrument::find(instrument).hasStrings());
}

bool GameOptions::saveConfig()
{
    QSettings settings(settingsFileName,QSettings::IniFormat);
    settings.remove("dirLibrary"); //or the folders removed from the end of the list would stay
    settings.beginWriteArray("dirLibrary", dirLibrary.size());
    for (int i = 0; i < dirLibrary.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue("dir", dirLibrary.at(i).path());
    }
    settings.endArray();

    settings.remove("fileLibrary");
    settings.beginWriteArray("fileLibrary", fileLibrary.size());
    for (int i = 0; i < fileLibrary.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue("file", fileLibrary.at(i));
    }
    settings.endArray();
    settings.setValue("hiddenFiles", hiddenFiles);

    //save port config
    settings.setValue("MIDIinPortName", MIDIinPortName);
    settings.setValue("MIDIoutPortName", MIDIoutPortName);
    settings.setValue("soundBank", soundBank);
    settings.setValue("soundBuffer", soundBuffer);
    settings.setValue("reverb", reverb);
    settings.setValue("metronomeVolume", metronomeVolume);

    //save time B4 restart
    settings.setValue("timeB4Restart", timeB4Restart);
    settings.setValue("instrument", instrument);
    settings.setValue("onlySongFrets", onlySongFrets);
    settings.setValue("neck/closingFrame", neck.closingFrame);
    settings.setValue("neck/perspective", neck.perspective);
    settings.setValue("neck/squeezedHeight", neck.squeezedHeight);
    settings.setValue("neck/neckPart", neck.neckPart);
    settings.setValue("neck/shadows", neck.shadows);
    settings.setValue("neck/lowestOnTop", neck.lowestOnTop);
    settings.setValue("neck/acceleration", neck.acceleration);
    settings.setValue("showMeasures", showMeasures);
    settings.setValue("showOctaves", showOctaves);
    settings.setValue("volume", volume);
    settings.setValue("transpose", transpose);
    settings.setValue("visibleTime", visibleTime);
    if (separateChannelsChoice) settings.setValue("separateChannelsChoice", *separateChannelsChoice);
    else settings.remove("separateChannelsChoice");
    settings.setValue("forwardKeyboard", forwardKeyboard);
    settings.setValue("keyboardVolume", keyboardVolume);
    settings.setValue("language", language);
    settings.setValue("showLibrary", showLibrary);
    settings.setValue("windowGeometry", windowGeometry);
    settings.setValue("useTrackColorForKeys", useTrackColorForKeys);


    //save colors ;
    settings.setValue("backgroundColor", backgroundColor.rgba());
    settings.setValue("keyboardNoteColor", keyboardNoteColor.rgba());

    settings.beginWriteArray("MIDINoteColors");
    for (int i = 0; i < MIDINoteColors.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue("MIDINoteColor", MIDINoteColors.at(i).rgba());
    }
    settings.endArray();

    settings.sync();
    return settings.status() == QSettings::NoError;
}

//up to version 1.0, settings.ini was in the current folder : copy it the first time
void GameOptions::importOldConfig()
{
    if (QFile::exists(settingsFileName)) return;
    for (const QString &folder : {QDir::currentPath(), QCoreApplication::applicationDirPath()})
    {
        const QString oldFile = folder + "/settings.ini";
        if (!QFile::exists(oldFile)) continue;
        if (!QSettings(oldFile, QSettings::IniFormat).contains("timeB4Restart")) continue; //not ours
        QDir().mkpath(QFileInfo(settingsFileName).path());
        if (QFile::copy(oldFile, settingsFileName)) return;
    }
}

bool GameOptions::loadConfig()
{
    //set needed info for settings and load settings
    QCoreApplication::setOrganizationName("TTDMandHelpingFriends");
    QCoreApplication::setOrganizationDomain("https://github.com/ttdm/symphonium");
    QCoreApplication::setApplicationName("Synphonium");

    importOldConfig();
    QSettings settings(settingsFileName,QSettings::IniFormat);

    //read DirList
    int size = settings.beginReadArray("dirLibrary");
    for (int i = 0; i < size; ++i) {
        settings.setArrayIndex(i);
        dirLibrary.push_back(QDir(settings.value("dir").toString()));
    }
    settings.endArray();

    //read fileList
    size = settings.beginReadArray("fileLibrary");
    for (int i = 0; i < size; ++i) {
        settings.setArrayIndex(i);
        fileLibrary.push_back(settings.value("file").toString());
    }
    settings.endArray();

    if (settings.contains("MIDIinPortName")) MIDIinPortName = settings.value("MIDIinPortName").toString();
    if (settings.contains("MIDIoutPortName")) MIDIoutPortName = settings.value("MIDIoutPortName").toString();
    if (settings.contains("timeB4Restart")) timeB4Restart = settings.value("timeB4Restart").toDouble();

    hiddenFiles = settings.value("hiddenFiles").toStringList();
    instrument = settings.value("instrument", instrument).toString();
    onlySongFrets = settings.value("onlySongFrets", onlySongFrets).toBool();
    neck.closingFrame = settings.value("neck/closingFrame", neck.closingFrame).toBool();
    neck.perspective = std::clamp(settings.value("neck/perspective", neck.perspective).toInt(), 0, 100);
    neck.squeezedHeight = settings.value("neck/squeezedHeight", neck.squeezedHeight).toBool();
    neck.neckPart = std::clamp(settings.value("neck/neckPart", neck.neckPart).toInt(), 3, 6);
    neck.shadows = std::clamp(settings.value("neck/shadows", neck.shadows).toInt(), 0, 100);
    neck.lowestOnTop = settings.value("neck/lowestOnTop", neck.lowestOnTop).toBool();
    neck.acceleration = std::clamp(settings.value("neck/acceleration", neck.acceleration).toInt(), 0, 100);
    showMeasures = settings.value("showMeasures", showMeasures).toBool();
    showOctaves = settings.value("showOctaves", showOctaves).toBool();
    soundBank = settings.value("soundBank").toString();
    soundBuffer = std::clamp(settings.value("soundBuffer", soundBuffer).toInt(), 32, 4096);
    metronomeVolume = std::clamp(settings.value("metronomeVolume", metronomeVolume).toInt(), 10, 200);
    reverb = std::clamp(settings.value("reverb", reverb).toInt(), 0, 100);
    volume = std::clamp(settings.value("volume", volume).toInt(), 0, 500);
    transpose = std::clamp(settings.value("transpose", transpose).toInt(), -50, 50);
    visibleTime = std::clamp(settings.value("visibleTime", visibleTime).toDouble(), 1., 20.);
    if (settings.contains("separateChannelsChoice")) separateChannelsChoice = settings.value("separateChannelsChoice").toBool();
    forwardKeyboard = settings.value("forwardKeyboard", forwardKeyboard).toBool();
    keyboardVolume = std::clamp(settings.value("keyboardVolume", keyboardVolume).toInt(), 0, 200);
    language = settings.value("language").toString();
    showLibrary = settings.value("showLibrary", showLibrary).toBool();
    windowGeometry = settings.value("windowGeometry").toByteArray();
    useTrackColorForKeys = settings.value("useTrackColorForKeys", useTrackColorForKeys).toBool();

    if (settings.contains("backgroundColor")) backgroundColor = QColor::fromRgba(settings.value("backgroundColor").toUInt());
    if (settings.contains("keyboardNoteColor")) keyboardNoteColor = QColor::fromRgba(settings.value("keyboardNoteColor").toUInt());

    QVector<QColor> colors = MIDINoteColors;
    size = settings.beginReadArray("MIDINoteColors");
    for (int i = 0; i < size && i < colors.size(); ++i) {
        settings.setArrayIndex(i);
        colors[i] = QColor::fromRgba(settings.value("MIDINoteColor").toUInt());
    }
    settings.endArray();
    //version 1.0 saved the same blue for every track, unless the user had chosen other colors
    if (colors.count(QColor(0x31, 0x8C, 0xE7)) != colors.size()) MIDINoteColors = colors;

    return true;
}
