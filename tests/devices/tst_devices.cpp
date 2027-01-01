// MIDI input and output: finding the ports, reading the keys
#include "testsupport.h"

class TestDevices : public QObject
{
    Q_OBJECT

    QScopedPointer<Sandbox> sandbox;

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
        QCOMPARE(m.midiin->openedPort, 1);
        QCOMPARE(m.midiout->openedPort, 1);
        QVERIFY(!m.options.isConfigModified); // same devices: nothing to ask when closing
    }

    void twoIdenticalDevicesAreNotMixedUp()
    {
        RtMidiIn::ports = {"Piano:Piano MIDI 1 20:0", "Piano:Piano MIDI 1 24:0"};
        GameManager m;
        m.createRTMIDIobjects();
        m.options.MIDIinPortName = "Piano:Piano MIDI 1 24:0";
        m.options.MIDIoutPortName = "Synth";
        m.connectRTMIDIatStart();
        QCOMPARE(m.midiin->openedPort, 1);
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
        m.midiin->queue.push_back({144, 60, 80});
        m.update();
        QCOMPARE(m.currPressedNotes.size(), size_t(1));
        m.currPressedNotes.clear(); // what a loop or a new song does
        m.midiin->queue.push_back({(unsigned char)status, 60, 0});
        m.update();
        QVERIFY(m.currPressedNotes.empty());
    }
};

QTEST_MAIN(TestDevices)
#include "tst_devices.moc"
