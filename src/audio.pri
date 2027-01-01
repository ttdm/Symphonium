# The built-in synthesizer and its audio device, for the application and its tests
QT += network
!exists($$PWD/../libs/external/fluidsynth/.version): error("Libraries are missing: run scripts/get-dependencies.sh (in Git Bash on Windows), then qmake again")
include($$PWD/../libs/fluidsynth/fluidsynth.pri)
include($$PWD/../libs/archives.pri)
SOURCES += $$PWD/archive.cpp $$PWD/soundbanks.cpp $$PWD/synthoutput.cpp
HEADERS += $$PWD/archive.h $$PWD/audiodevice.h $$PWD/soundbanks.h $$PWD/synthoutput.h
