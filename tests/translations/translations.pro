include(../test.pri)
include(../../translations/translations.pri)
SOURCES += tst_translations.cpp
DEFINES += SOURCE_FOLDER=\\\"$$clean_path($$PWD/../..)\\\"
