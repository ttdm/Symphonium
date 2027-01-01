// MIDI input and output: finding the ports, reading the keys
#include "fakeaudio.h"
#include "soundbank.h"
#include "soundbanks.h"
#include "testsupport.h"

class TestDevices : public QObject
{
    Q_OBJECT

    QScopedPointer<Sandbox> sandbox;

    QString song(const QList<Note> &notes, int tracks = 1) { return writeMidi(sandbox->path("song.mid"), notes, tracks); }

private slots:
    void init() { sandbox.reset(new Sandbox); }
    void cleanup() { sandbox.reset(); }

    void savedPortIsFoundWithAnotherAlsaNumber()
    {
        RtMidiIn::ports = {"Midi Through:Midi Through Port-0 14:0", "Piano:Piano MIDI 1 28:0"};
        RtMidiOut::ports = {"Midi Through:Midi Through Port-0 14:0", "FLUID Synth (812):port 130:0"};
        GameManager m;
        m.createRTMIDIobjects();
        m.options.MIDIinPortName = "Piano:Piano MIDI 1 20:0";
        m.options.MIDIoutPortName = "FLUID Synth (812):port 128:0";
        m.connectRTMIDIatStart();
        QVERIFY(m.isMIDIDeviceReady);
        QCOMPARE(m.midiin->openedPort.load(), 1);
        QCOMPARE(RtMidiOut::instance.load()->openedPort.load(), 1);
        QVERIFY(!m.options.isConfigModified); // same devices: nothing to ask when closing
    }

    void defaultPortIsARealDevice()
    {
        // "Midi Through" sends back what it receives, and RtMidi ports are our own
        RtMidiIn::ports = {"Midi Through:Midi Through Port-0 14:0", "Piano:Piano MIDI 1 28:0"};
        RtMidiOut::ports = {"Midi Through:Midi Through Port-0 14:0", "RtMidi Input Client:RtMidi Input 128:0", "Piano:Piano MIDI 1 28:0"};
        GameManager m;
        m.createRTMIDIobjects();
        m.connectRTMIDIToDefault();
        QCOMPARE(m.midiin->openedPort.load(), 1);
        QCOMPARE(RtMidiOut::instance.load()->openedPort.load(), 2);
    }

    // without any real device to play the sound, it comes from the application. But nobody chose it
    void builtInSoundIsTheLastResort_data()
    {
        QTest::addColumn<std::vector<std::string>>("outputs");
        QTest::addColumn<bool>("isBuiltIn");
        using Ports = std::vector<std::string>;
        QTest::newRow("nothing") << Ports{} << true;
        QTest::newRow("Linux without device") << Ports{"Midi Through:Midi Through Port-0 14:0"} << true;
        QTest::newRow("Windows without device") << Ports{"Microsoft GS Wavetable Synth 0"} << true;
        QTest::newRow("Windows with a piano") << Ports{"Microsoft GS Wavetable Synth 0", "Piano 1"} << false;
    }
    void builtInSoundIsTheLastResort()
    {
        QFETCH(std::vector<std::string>, outputs);
        QFETCH(bool, isBuiltIn);
        RtMidiOut::ports = outputs;
        GameManager m;
        QStringList messages;
        m.notify = [&](const QString &message) { messages << message; };
        m.createRTMIDIobjects();
        QVERIFY(!m.connectRTMIDIatStart());
        m.connectRTMIDIToDefault();
        QCOMPARE(m.isSynthUsed(), isBuiltIn);
        QVERIFY(m.isMIDIDeviceReady);
        QVERIFY(m.hasKeyboard());
        QCOMPARE(m.options.isConfigModified, !isBuiltIn); // the next time, a piano may be plugged in
        QCOMPARE(m.options.MIDIoutPortName, isBuiltIn ? QString() : QString("Piano 1"));
        QCOMPARE(messages, QStringList());
        QTRY_COMPARE(m.synth.state() != SynthOutput::Off, isBuiltIn);
    }

    void builtInSoundIsRememberedOnceChosen()
    {
        {
            GameManager m;
            m.createRTMIDIobjects();
            QVERIFY(m.connectRTMIDIobjects2ports(0, GameManager::SYNTH_PORT));
            QVERIFY(m.isSynthUsed());
            QCOMPARE(m.options.MIDIoutPortName, QString("builtin"));
            QDir().mkpath(Sandbox::configFolder());
            QVERIFY(m.options.saveConfig());
        }
        GameManager m;
        m.options.loadConfig();
        m.createRTMIDIobjects();
        QVERIFY(m.connectRTMIDIatStart()); // although there is a real output
        QVERIFY(m.isSynthUsed());

        // and the keyboard that it was used with is not there anymore
        RtMidiIn::ports = {"Other"};
        m.connectRTMIDIToDefault();
        QVERIFY(m.isSynthUsed());
        QCOMPARE(m.options.MIDIinPortName, QString("Keyboard"));

        QVERIFY(m.connectRTMIDIobjects2ports(0, 0)); // back to the device
        QVERIFY(!m.isSynthUsed());
        QTRY_COMPARE(m.synth.state(), SynthOutput::Off);
        QCOMPARE(m.options.MIDIoutPortName, QString("Synth"));
    }

    // the messages go to the synthesizer and not to the device, each instrument with its own sound
    void builtInSoundPlaysTheSong()
    {
        QDir().mkpath(SoundBanks::folder());
        writeBank(SoundBanks::folder() + "/GeneralUser-GS.sf2", {{0, 0, 500}, {0, 33, 200}});
        GameManager m;
        m.createRTMIDIobjects();
        m.connectRTMIDIobjects2ports(0, GameManager::SYNTH_PORT);
        QVERIFY(!m.options.separateChannels());
        QTRY_COMPARE(m.synth.state(), SynthOutput::Playing);
        m.selectMIDIFile(writeMidi(sandbox->path("bass.mid"), {}, 1, [](smf::MidiFile &file) {
            file.addPatchChange(0, 0, 3, 33);
            file.addNoteOn(0, 0, 3, 60, 100);
            file.addNoteOff(0, 10000, 3, 60, 0);
        }));
        RtMidiOut::clearSent();
        m.seek(0);
        m.isMIDIPlaying = true;
        play(m, 0.1);
        std::vector<float> samples;
        for (int i = 0; i < 101; i++) // the time of the engine is not the real one
        {
            const std::vector<float> part = FakeAudio::render(480, (100 + i * 10) * Time(1'000'000));
            samples.insert(samples.end(), part.begin(), part.end());
        }
        int periods = 0;
        for (std::size_t i = 2; i < samples.size(); i += 2) periods += samples[i - 2] < 0 && samples[i] >= 0;
        QVERIFY2(std::abs(periods - 200) < 5, qPrintable(QString::number(periods)));
        QVERIFY(RtMidiOut::sent().empty());
    }

    void notesSentBackByTheDeviceAreNotKeyPresses()
    {
        GameManager m;
        load(m, song({{0, 0.1, 1, 60}, {1, 0.1, 1, 40}}, 2));
        m.gameMode = 2;
        m.selectedTrack = 1;
        m.seek(0);
        play(m, 0.11);
        QCOMPARE(notesOn(RtMidiOut::sent())[40], 1);
        for (const MidiMsg &message : RtMidiOut::sent()) m.midiin->receive(message);
        m.readMIDIin();
        QVERIFY(m.currPressedNotes.empty());

        press(m, 40); // now a real one, with the same velocity
        QCOMPARE(m.currPressedNotes, std::set<int>({40}));
        release(m, 40);
        QVERIFY(m.currPressedNotes.empty());
    }

    void forwardedMessagesDoNotLoopForever()
    {
        GameManager m;
        m.createRTMIDIobjects();
        m.restreamMIDIIn = true;
        m.sendSettings();
        m.midiin->receive({144, 60, 80});
        m.midiin->receive({176, 64, 127});
        m.readMIDIin();
        QCOMPARE(RtMidiOut::sent().size(), size_t(2));
        for (const MidiMsg &message : RtMidiOut::sent()) m.midiin->receive(message);
        m.readMIDIin();
        QCOMPARE(RtMidiOut::sent().size(), size_t(2));
        QCOMPARE(m.currPressedNotes, std::set<int>({60}));
    }

    void repeatedKeyIsNotAnEcho()
    {
        GameManager m;
        m.createRTMIDIobjects();
        m.restreamMIDIIn = true;
        m.sendSettings();
        for (int i = 0; i < 4; i++) // always with the same velocity, like a pad
        {
            press(m, 60);
            QCOMPARE(m.currPressedNotes, std::set<int>({60}));
            play(m, 0.02);
            release(m, 60);
            QVERIFY(m.currPressedNotes.empty());
            play(m, 0.02);
        }
        QCOMPARE(RtMidiOut::sent().size(), size_t(8));
    }

    void twoIdenticalDevicesAreNotMixedUp()
    {
        RtMidiIn::ports = {"Piano:Piano MIDI 1 20:0", "Piano:Piano MIDI 1 24:0"};
        GameManager m;
        m.createRTMIDIobjects();
        m.options.MIDIinPortName = "Piano:Piano MIDI 1 24:0";
        m.options.MIDIoutPortName = "Synth";
        m.connectRTMIDIatStart();
        QCOMPARE(m.midiin->openedPort.load(), 1);
    }

    void keysAreReadOnEveryChannel_data()
    {
        QTest::addColumn<int>("channel");
        QTest::addColumn<bool>("isNoteOffUsed");
        for (int channel : {0, 1, 8, 10, 15})
        {
            QTest::addRow("channel %d, note off", channel + 1) << channel << true;
            QTest::addRow("channel %d, note on with velocity 0", channel + 1) << channel << false;
        }
    }
    void keysAreReadOnEveryChannel()
    {
        QFETCH(int, channel);
        QFETCH(bool, isNoteOffUsed);
        GameManager m;
        m.createRTMIDIobjects();
        m.midiin->receive({(unsigned char)(0x90 + channel), 60, 80});
        m.readMIDIin();
        QCOMPARE(m.currPressedNotes, std::set<int>({60}));
        m.midiin->receive({(unsigned char)((isNoteOffUsed ? 0x80 : 0x90) + channel), 60, (unsigned char)(isNoteOffUsed ? 64 : 0)});
        m.readMIDIin();
        QVERIFY(m.currPressedNotes.empty());
    }

    void rhythmsOfTheKeyboardAreNotKeyPresses()
    {
        GameManager m;
        m.createRTMIDIobjects();
        m.midiin->receive({0x99, 36, 80});
        m.readMIDIin();
        QVERIFY(m.currPressedNotes.empty());
    }

    void keySentOnTwoChannelsIsHeldUntilBothAreReleased()
    {
        GameManager m;
        m.createRTMIDIobjects();
        for (const MidiMsg &message : {MidiMsg{0x90, 60, 80}, MidiMsg{0x91, 60, 80}, MidiMsg{0x80, 60, 0}}) m.midiin->receive(message);
        m.readMIDIin();
        QCOMPARE(m.currPressedNotes, std::set<int>({60}));
        m.midiin->receive({0x81, 60, 0});
        m.readMIDIin();
        QVERIFY(m.currPressedNotes.empty());
    }

    void keysOfThePreviousKeyboardAreForgotten()
    {
        GameManager m;
        m.createRTMIDIobjects();
        press(m, 60);
        m.connectRTMIDIobjects2ports(0, 0);
        QVERIFY(m.currPressedNotes.empty());
    }

    void noNoteIsStuckOnThePreviousDevice()
    {
        RtMidiOut::ports = {"Synth", "Other"};
        GameManager m;
        load(m, song({{0, 0.1, 5, 60}}));
        m.restreamMIDIIn = true;
        m.seek(0);
        play(m, 0.2);
        m.midiin->receive({0x95, 70, 80});
        QCOMPARE(sounding(RtMidiOut::sent()), std::set<int>({60, 5 * 128 + 70}));
        m.connectRTMIDIobjects2ports(0, 1);
        QVERIFY(sounding(RtMidiOut::sent()).empty());
        QCOMPARE(RtMidiOut::instance.load()->openedPort.load(), 1);
    }

    void keyReleasedAfterTheSongRestarted_data()
    {
        QTest::addColumn<int>("status");
        QTest::newRow("note off") << 128;
        QTest::newRow("note on, velocity 0") << 144;
    }
    void keyReleasedAfterTheSongRestarted()
    {
        QFETCH(int, status);
        GameManager m;
        m.createRTMIDIobjects();
        m.isMIDIDeviceReady = true;
        m.midiin->receive({144, 60, 80});
        m.update();
        QCOMPARE(m.currPressedNotes.size(), size_t(1));
        m.currPressedNotes.clear(); // what a loop or a new song does
        m.midiin->receive({(unsigned char)status, 60, 0});
        m.update();
        QVERIFY(m.currPressedNotes.empty());
    }
};

QTEST_MAIN(TestDevices)
#include "tst_devices.moc"
