# Shared by the test programs and by the library of the code they test
QT += core gui widgets network
CONFIG += c++20

# The fake RTMIDI/RtMidi.h must be found before the real one
INCLUDEPATH += $$PWD/support $$PWD/../src $$PWD/../libs
