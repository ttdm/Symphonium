# The built-in synthesizer and its audio device, for the application and its tests
QT += network
include($$PWD/../libs/fluidsynth/fluidsynth.pri)
include($$PWD/../libs/archives.pri)
SOURCES += $$PWD/archive.cpp $$PWD/soundbanks.cpp $$PWD/synthoutput.cpp
HEADERS += $$PWD/archive.h $$PWD/audiodevice.h $$PWD/soundbanks.h $$PWD/synthoutput.h
