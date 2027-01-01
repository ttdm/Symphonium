# The real audio device: not in the tests, which use tests/support/fakeaudio.cpp instead.
# miniaudio opens the libraries of the system by itself: there is nothing to link.
SOURCES += $$PWD/audiodevice.cpp $$PWD/../libs/miniaudio/miniaudio_device.c
HEADERS += $$PWD/../libs/external/miniaudio/miniaudio.h
linux {
    LIBS += -ldl -lpthread
    # Without these headers (libpipewire-0.3-dev), the sound goes through PulseAudio or ALSA, with more latency.
    # The library is opened when it is present on the computer, so it is not linked either.
    PIPEWIRE = $$system(pkg-config --cflags-only-I libpipewire-0.3)
    isEmpty(PIPEWIRE) {
        message("PipeWire headers not found: no direct PipeWire output")
    } else {
        SOURCES += $$PWD/pipewiredevice.cpp
        DEFINES += HAVE_PIPEWIRE
        QMAKE_CXXFLAGS += $$replace(PIPEWIRE, "^-I", "-isystem")
    }
}
