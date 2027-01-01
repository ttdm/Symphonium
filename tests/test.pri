# Included by each test program, which only has to define SOURCES
include(common.pri)
QT += testlib
CONFIG += testcase console
CONFIG -= app_bundle
TARGET = tst_$$basename(_PRO_FILE_PWD_)

HEADERS += $$PWD/support/testsupport.h
LIBS += -L$$OUT_PWD/../lib -lsymphonium
win32: LIBS += -lole32
unix: PRE_TARGETDEPS += $$OUT_PWD/../lib/libsymphonium.a
