# The code of the application, except main.cpp and RtMidi, built once for all the tests
include(../common.pri)
TEMPLATE = lib
CONFIG += staticlib
TARGET = symphonium
DESTDIR = $$OUT_PWD/../lib

APP = $$PWD/../..
SOURCES += $$files($$APP/libs/MIDIFile/src/*.cpp) \
    $$APP/src/displayarea.cpp $$APP/src/displaystudio.cpp $$APP/src/fingering.cpp $$APP/src/fretboardview.cpp $$APP/src/guitarpro.cpp $$APP/src/guitarprobinary.cpp $$APP/src/guitarprocontainers.cpp $$APP/src/guitarproxml.cpp $$APP/src/instrument.cpp $$APP/src/instrumentview.cpp $$APP/src/pianoview.cpp $$APP/src/recorder.cpp $$APP/src/review.cpp $$APP/src/reviewpanel.cpp $$APP/src/sessions.cpp $$APP/src/songnotes.cpp \
    $$APP/src/gamemanager.cpp $$APP/src/midiengine.cpp $$APP/src/gameoptions.cpp $$APP/src/symphonium.cpp \
    $$APP/src/librarypanel.cpp $$APP/src/preferences.cpp $$APP/src/language.cpp $$APP/src/theme.cpp $$APP/src/widgets.cpp $$APP/src/worker.cpp
HEADERS += $$APP/src/displayarea.h $$APP/src/displaystudio.h $$APP/src/neckstyle.h $$APP/src/fingering.h $$APP/src/fretboardview.h $$APP/src/guitarpro.h $$APP/src/guitarproscore.h $$APP/src/instrument.h $$APP/src/instrumentview.h $$APP/src/pianoview.h $$APP/src/recorder.h $$APP/src/review.h $$APP/src/reviewpanel.h $$APP/src/reviewresult.h $$APP/src/sessions.h $$APP/src/songnotes.h \
    $$APP/src/gamemanager.h $$APP/src/midiengine.h $$APP/src/midiportoutput.h $$APP/src/soundoutput.h $$APP/src/gameoptions.h $$APP/src/symphonium.h \
    $$APP/src/librarypanel.h $$APP/src/preferences.h $$APP/src/language.h $$APP/src/theme.h $$APP/src/widgets.h $$APP/src/worker.h
FORMS += $$APP/src/symphonium.ui
# Everything about the sound, except the real audio device
include($$APP/src/audio.pri)
SOURCES += $$PWD/../support/fakeaudio.cpp
HEADERS += $$PWD/../support/fakeaudio.h
