# The code of the application, except main.cpp and RtMidi, built once for all the tests
include(../common.pri)
TEMPLATE = lib
CONFIG += staticlib
TARGET = symphonium
DESTDIR = $$OUT_PWD/../lib

APP = $$PWD/../..
SOURCES += $$files($$APP/libs/MIDIFile/src/*.cpp) \
    $$APP/displayarea.cpp $$APP/gamemanager.cpp $$APP/gameoptions.cpp $$APP/symphonium.cpp
HEADERS += $$APP/displayarea.h $$APP/gamemanager.h $$APP/gameoptions.h $$APP/symphonium.h
FORMS += $$APP/symphonium.ui
