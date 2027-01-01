# The synthesizer, built with the application: same step on the 3 systems (see symphonium/README)
FLUID = $$PWD/../external/fluidsynth
INCLUDEPATH += $$PWD/symphonium $$FLUID/include $$FLUID/src $$FLUID/src/bindings $$FLUID/src/drivers $$FLUID/src/gentables \
    $$FLUID/src/midi $$FLUID/src/rvoice $$FLUID/src/sfloader $$FLUID/src/synth $$FLUID/src/utils \
    $$PWD/../external/gcem/include $$PWD/../external/stb
DEFINES += STB_VORBIS_NO_STDIO STB_VORBIS_NO_PUSHDATA_API
SOURCES += $$files($$FLUID/src/*.c, true) $$files($$FLUID/src/*.cpp, true) \
    $$PWD/symphonium/nodrivers.c $$PWD/symphonium/vorbis.c
unix: LIBS += -lm -lpthread
