# The built-in synthesizer and its audio device, for the application and its tests
include($$PWD/../libs/fluidsynth/fluidsynth.pri)
SOURCES += $$PWD/soundbanks.cpp $$PWD/synthoutput.cpp
HEADERS += $$PWD/audiodevice.h $$PWD/soundbanks.h $$PWD/synthoutput.h
