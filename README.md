# Symphonium

A tool to help when learning to play the piano.

To download the latest versions on all platforms, see the [releases](https://github.com/ttdm/symphonium/releases/latest).
You can also find around 40 MIDI files to download on the [website](https://symphonium.net/). 

The following ReadMe is focused on technical users that would want to build the project from its sources.
Non technical users will probably get more informations from reading the [website](https://symphonium.net/).


1. How to compile
2. Tests
3. Translations
4. First steps inside the soft
5. Future devlopments
6. Acknowledgments

-----------------------------------------------

### How to compile

It's pretty simple : It's a QT Creator project so you will QT Creator for your plaform.
And that's all. All the others libraries are shipped (as sources or .Lib) with the project. 

So you only need to open the project file (.pro) with QT Creator and then you can build and run with Ctrl+R

To hear the built-in sound, also run `scripts/get-soundbank.sh` once (in Git Bash on Windows), then qmake again: it downloads
the sounds of the instruments (31 MB) to `soundbanks/`, checks them, and the build takes them from there.

Compilation options, directly by editing the Symphonium.pro file : 
- line 20-28, you get to choose the MIDI input/output library you will use and to link it. 
- By default, it will select ALSA for linux (and link it); and WindowsMM for windows. You can also, if you want, switch to JACK when using linux. 
- Here is the list of all possibilities and the constants to define : Linux (ALSA & JACK), Macintosh OS X (CoreMIDI & JACK), and Windows (Multimedia Library) using the following constant : WINDOWS_MM, MACOSX_CORE, LINUX_ALSA, UNIX_JACK. 

On Linux, install the development files of PipeWire (`libpipewire-0.3-dev` or `pipewire-devel`, already in `pipewire` on Arch) for the fastest
built-in sound. Without them it goes through PulseAudio or ALSA. The application does not need PipeWire to start.

It does compile using the 3 default options, I never tested it with JACK.  

-----------------------------------------------

### Tests

The tests run the real code of the application with a fake MIDI port: no MIDI device is needed.
There is one test program per topic in `tests/`; `make check` runs them all:

    mkdir build-tests && cd build-tests
    qmake ../tests/tests.pro && make
    QT_QPA_PLATFORM=offscreen make check

The CI also runs them on Linux, Windows and macOS for each pull request.

-----------------------------------------------

### Translations

Symphonium uses the language of the system. Another one can be chosen in the preferences.
The translations are in `translations/symphonium_<language>.ts`. The languages marked "(AI)" in the preferences were translated by an AI and not checked yet.
Corrections by native speakers are welcome: edit these files with Qt Linguist or a text editor. Once a language is checked, remove its "(AI)" in `src/language.cpp`.

After adding or changing a text in the code, update these files, then translate the new texts (the tests fail if one is missing):

    lupdate src -no-obsolete -locations none -ts translations/symphonium_*.ts

To add a language, add it to `src/language.cpp` and to `translations/translations.pri`, then run `lupdate src -locations none -ts translations/symphonium_<language>.ts`.
If Qt is not translated in this language, also add a `qtbase_<language>.ts`, like the Indonesian one.

-----------------------------------------------

### First steps inside the soft

1. Add MIDI files (".mid"), Guitar Pro files (".gp3", ".gp4", ".gp5", ".gpx", ".gp") or a folder with the buttons below the library, on the left.

2. Choose your MIDI devices in "File > MIDI devices...". Without any MIDI device, Symphonium plays the songs with its built-in sound: you can listen to them in the "Listen" mode, but the two other modes need a MIDI keyboard.

3. Choose a song, then Listen, Learn (the song waits for you) or Play.

4. To play the bass or the guitar, choose your instrument in the settings, at the top right: the piano is replaced by the neck, and the bass or guitar track of the song is selected.

To type a value (speed, volume, times of the loop...), click on it, type, then press Enter. A double click sets the speed or the volume back to 100%.

| Shortcut | |
|---|---|
| Space | Play / Pause |
| S | Stop |
| Left / Right | Back / Forward |
| Ctrl+O, Ctrl+Shift+O | Add files, add a folder |
| Ctrl+L | Show or hide the library |
| Delete | Remove the selected song from the library |
| F11, Escape | Full screen |
| Ctrl+, | Preferences |

-----------------------------------------------

### Future devlopments

Important / Fixes :
- adding a metronom which isn't that straightforward since there are plenty of rythm
change in complex classical MIDI pieces.

Minor / For later :
- resetSettings and resetLibrary options
- improve the library : MIDI file durations, note number, difficulty estimation (note/sec?)
- add in game points ?
- make it usable with any piano by analyzing the input sounds and not the MIDI inputs.

	-----------------------------------------------

### Acknowledgments

This soft has been inspired by Synthesia and PianoFromAbove but one is closed source and
 commercial and the other is focused on windows only and is starting to get quite old.
After taking advices from better devs than myself, it would appear that it was faster
 to create this soft from scratch than to build on PFA which explain why I created nearly a copy of PFA.

The following libraries are used in the soft : 
- Qt
- RTMIDI
- MIDIFile
- FluidSynth 2.6.4 (LGPL 2.1 or later), the built-in synthesizer, with GCE-Math (Apache 2.0). What was left out and changed is in `libs/fluidsynth/symphonium/README`.
- miniaudio (MIT-0 or public domain), to open the audio output of the 3 systems
- stb_vorbis (MIT or public domain), for the compressed sound banks
- LZMA SDK (public domain) and bzip2 (BSD), to read the archives of the sound banks

The sounds of the instruments come from [GeneralUser GS](https://www.schristiancollins.com/generaluser) 2.0.3 by S. Christian Collins (its licence is given with it).
The other banks are downloaded from their authors only when the user asks for them: MuseScore General (MIT), Upright piano KW (CC0),
YDP grand piano and Salamander grand piano (CC BY 3.0).

Now that an alpha version is available, I'm totally open to contributions !
Thanks to the ones that already took some time to improve Symphonium : 
- zemser
- probonopd
