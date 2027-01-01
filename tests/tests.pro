# Tests of the real application code, with a fake RtMidi (no MIDI device needed).
# Run: qmake tests/tests.pro && make && ./tests      (one test: ./tests name)
QT += core gui widgets testlib
CONFIG += c++17 console testcase
CONFIG -= app_bundle
TARGET = tests

# The fake RTMIDI/RtMidi.h must be found before the real one
INCLUDEPATH += $$PWD/fake $$PWD/.. $$PWD/../libs

SOURCES += tests.cpp \
    $$files($$PWD/../libs/MIDIFile/src/*.cpp) \
    ../displayarea.cpp ../gamemanager.cpp ../gameoptions.cpp ../symphonium.cpp
HEADERS += ../displayarea.h ../gamemanager.h ../gameoptions.h ../symphonium.h
FORMS += ../symphonium.ui
