QT += core gui

greaterThan(QT_MAJOR_VERSION, 4): QT += widgets

CONFIG += c++20

# Shown in Help > About, and in the properties of the Windows and macOS applications
VERSION = 1.1.0
DEFINES += APP_VERSION=\\\"$$VERSION\\\"

# The folling define makes your compiler emit warnings if you use
# any Qt feature that has been marked deprecated (the exact warnings
# depend on your compiler). Please consult the documentation of the
# deprecated API in order to know how to port your code away from it.
DEFINES += QT_DEPRECATED_WARNINGS

# You can also make your code fail to compile if it uses deprecated APIs.
# In order to do so, uncomment the following line.
# You can also select to disable deprecated APIs only up to a certain version of Qt.
#DEFINES += QT_DISABLE_DEPRECATED_BEFORE=0x060000    # disables all the APIs deprecated before Qt 6.0.0

RC_ICONS = resources/symphonium.ico

#TODO choose your MIDI intput/output library
#TODO LIBS and INCLUDEPATH must be edited to link your chosen MIDI intput/output library
win32: DEFINES += RTMIDI_API_WINMM
win32: LIBS += -L$$PWD/'libs/winMM' -lWinMM-x64 -lole32
win32: PRE_TARGETDEPS += $$PWD/'libs/winMM/WinMM-x64.lib'
unix:!macx: DEFINES += RTMIDI_API_ALSA
unix:!macx: LIBS += -lm -lasound -pthread
macx: DEFINES += RTMIDI_API_CORE
macx: LIBS += -framework CoreMIDI -framework CoreAudio -framework CoreFoundation

INCLUDEPATH += src/ libs/

SOURCES += \
    libs/MIDIFile/src/Binasc.cpp \
    libs/MIDIFile/src/MidiEvent.cpp \
    libs/MIDIFile/src/MidiEventList.cpp \
    libs/MIDIFile/src/MidiFile.cpp \
    libs/MIDIFile/src/MidiMessage.cpp \
    libs/RTMIDI/RtMidi.cpp \
    src/displayarea.cpp \
    src/displaystudio.cpp \
    src/fingering.cpp \
    src/fretboardview.cpp \
    src/gamemanager.cpp \
    src/gameoptions.cpp \
    src/guitarpro.cpp \
    src/guitarprobinary.cpp \
    src/guitarprocontainers.cpp \
    src/guitarproxml.cpp \
    src/instrument.cpp \
    src/instrumentview.cpp \
    src/language.cpp \
    src/librarypanel.cpp \
    src/main.cpp \
    src/midiengine.cpp \
    src/pianoview.cpp \
    src/preferences.cpp \
    src/recorder.cpp \
    src/review.cpp \
    src/reviewpanel.cpp \
    src/sessions.cpp \
    src/songnotes.cpp \
    src/symphonium.cpp \
    src/theme.cpp \
    src/widgets.cpp \
    src/worker.cpp

HEADERS += \
    libs/MIDIFile/include/Binasc.h \
    libs/MIDIFile/include/MidiEvent.h \
    libs/MIDIFile/include/MidiEventList.h \
    libs/MIDIFile/include/MidiFile.h \
    libs/MIDIFile/include/MidiMessage.h \
    libs/RTMIDI/RtMidi.h \
    src/displayarea.h \
    src/displaystudio.h \
    src/fingering.h \
    src/fretboardview.h \
    src/gamemanager.h \
    src/gameoptions.h \
    src/guitarpro.h \
    src/guitarproscore.h \
    src/instrument.h \
    src/instrumentview.h \
    src/language.h \
    src/librarypanel.h \
    src/midiengine.h \
    src/midiportoutput.h \
    src/neckstyle.h \
    src/pianoview.h \
    src/preferences.h \
    src/recorder.h \
    src/review.h \
    src/reviewpanel.h \
    src/reviewresult.h \
    src/sessions.h \
    src/songnotes.h \
    src/soundoutput.h \
    src/symphonium.h \
    src/theme.h \
    src/widgets.h \
    src/worker.h

FORMS += \
    src/symphonium.ui

include(src/audio.pri)
include(src/audiodevice.pri)
include(translations/translations.pri)

# The sounds of the instruments: run scripts/get-dependencies.sh once. Too big for git.
BANKS = $$files($$PWD/soundbanks/GeneralUser-GS*)
isEmpty(BANKS) {
    warning("No sound bank: run scripts/get-dependencies.sh, or the built-in sound will be silent")
} else: macx {
    bundledbank.files = $$BANKS
    bundledbank.path = Contents/Resources/soundbanks
    QMAKE_BUNDLE_DATA += bundledbank
} else {
    !equals(OUT_PWD, $$PWD) {
        CONFIG += file_copies
        COPIES += copiedbank
        copiedbank.files = $$BANKS
        copiedbank.path = $$OUT_PWD/soundbanks
    }
}

linux-g++ {
    isEmpty(PREFIX) {
        PREFIX = /usr
    }
    target.path = $$PREFIX/bin

    desktop.path = $$PREFIX/share/applications/
    desktop.files += resources/symphonium.desktop
    icon.path = $$PREFIX/share/icons/hicolor/64x64/apps
    icon.files += resources/symphonium.png

    !isEmpty(BANKS) {
        bank.path = $$PREFIX/share/symphonium/soundbanks
        bank.files = $$BANKS
        INSTALLS += bank
    }

    INSTALLS += icon
    INSTALLS += desktop
    INSTALLS += target
}

# Default rules for deployment.
qnx: target.path = /tmp/$${TARGET}/bin
!isEmpty(target.path): INSTALLS += target
