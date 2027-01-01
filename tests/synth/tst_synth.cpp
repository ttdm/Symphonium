// The built-in synthesizer, with a fake audio device: nothing is heard
#include <QtTest>

#include "fakeaudio.h"
#include "soundbank.h"
#include "synthoutput.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <new>

// The thread of the sound must not allocate memory
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete" // the operators below go together
#endif
static thread_local bool isCounting = false;
static std::atomic<int> allocations{0};
void *operator new(std::size_t size)
{
    if (isCounting) allocations++;
    if (void *memory = std::malloc(size ? size : 1)) return memory;
    throw std::bad_alloc();
}
void operator delete(void *memory) noexcept { if (isCounting && memory) allocations++; std::free(memory); }
void operator delete(void *memory, std::size_t) noexcept { if (isCounting && memory) allocations++; std::free(memory); }

static const int RATE = 48000;
static const Time ms = 1'000'000;

static float peak(const std::vector<float> &samples)
{
    float result = 0;
    for (float sample : samples) result = std::max(result, std::abs(sample));
    return result;
}

// of the left channel, by counting its periods, rounded to 50 Hz because the note starts a little later
static int frequency(const std::vector<float> &samples)
{
    int periods = 0;
    for (std::size_t i = 2; i < samples.size(); i += 2) periods += samples[i - 2] < 0 && samples[i] >= 0;
    return int(std::lround(double(periods) * 2 * RATE / double(samples.size()) / 50)) * 50;
}

class TestSynth : public QObject
{
    Q_OBJECT
    QTemporaryDir dir;
    QString all, piano;
    Time time = 1000 * ms; // of the device

    SynthOutput::Settings settings(const QString &bank, const QString &topBank = {}) const
    {
        SynthOutput::Settings result;
        result.bank = bank.toStdString();
        result.topBank = topBank.toStdString();
        return result;
    }

    std::vector<float> listen(int frames, int buffer = 128)
    {
        std::vector<float> samples;
        for (int i = 0; i < frames; i += buffer)
        {
            std::vector<float> part(2 * std::size_t(buffer));
            {
                const std::lock_guard lock(FakeAudio::mutex);
                isCounting = true;
                if (AudioSource *source = FakeAudio::source) source->render(part.data(), buffer, time);
                isCounting = false;
            }
            samples.insert(samples.end(), part.begin(), part.end());
            time += Time(buffer) * 1'000'000'000 / RATE;
        }
        return samples;
    }
    static MidiMessage message(int a, int b = 0, int c = 0, int size = 3) { return {{std::uint8_t(a), std::uint8_t(b), std::uint8_t(c)}, std::uint8_t(size)}; }

private slots:
    void initTestCase()
    {
        all = writeBank(dir.filePath("all.sf2"), {{0, 0, 500}, {0, 33, 200}, {0, 1, 700}, {128, 0, 3000}});
        piano = writeBank(dir.filePath("piano.sf2"), {{0, 0, 1000}});
    }
    void init()
    {
        FakeAudio::isPlugged = true;
        FakeAudio::isLost = false;
        allocations = 0;
    }
    void cleanup() { QCOMPARE(allocations.load(), 0); }

    void playsNotes()
    {
        SynthOutput synth;
        QCOMPARE(synth.state(), SynthOutput::Off);
        synth.open(settings(all));
        QTRY_COMPARE(synth.state(), SynthOutput::Playing);
        QCOMPARE(FakeAudio::bufferSize.load(), 128);
        QCOMPARE(peak(listen(4800)), 0.f);

        synth.send(message(0x90, 60, 100), time);
        QCOMPARE(frequency(listen(RATE)), 500);
        synth.send(message(0x80, 60), time);
        listen(4800);
        QVERIFY(peak(listen(4800)) < 1e-4f); // and no reverberation

        synth.send(message(0xc0, 33, 0, 2), time);
        synth.send(message(0x90, 60, 100), time);
        QCOMPARE(frequency(listen(RATE)), 200);
        synth.silence();
        listen(4800);
        QVERIFY(peak(listen(4800)) < 1e-4f);

        synth.close();
        QTRY_COMPARE(synth.state(), SynthOutput::Off);
        QVERIFY(!FakeAudio::source);
    }

    void keyboardIsSeparateFromTheSong()
    {
        SynthOutput synth;
        synth.open(settings(all));
        QTRY_COMPARE(synth.state(), SynthOutput::Playing);
        listen(4800);
        const auto loudness = [&](float volume) {
            synth.sendKey(message(0x90, 60, 80), volume, time);
            listen(4800);
            const float result = peak(listen(4800));
            synth.sendKey(message(0x80, 60), volume, time);
            listen(RATE);
            return result;
        };
        synth.send(message(0xb0, 7, 64), time); // the usual volume of a song
        synth.send(message(0x90, 60, 80), time);
        listen(4800);
        const float song = peak(listen(4800));
        synth.sendKey(message(0x90, 60, 80), 1, time);
        synth.sendKey(message(0x80, 60), 1, time);
        listen(RATE);
        QVERIFY(std::abs(peak(listen(4800)) - song) < 0.05f * song); // the note of the song goes on
        synth.send(message(0x80, 60), time);
        listen(RATE);

        const float normal = loudness(1);
        QVERIFY(std::abs(normal / song - 2) < 0.15f);
        QVERIFY(std::abs(loudness(2) / normal - 2) < 0.15f);
        QVERIFY(loudness(0) < 1e-4f);
        synth.send(message(0xb0, 7, 10), time);
        QVERIFY(std::abs(loudness(1) / normal - 1) < 0.05f);

        synth.send(message(0xc0, 33, 0, 2), time);
        synth.sendKey(message(0x90, 60, 100), 1, time);
        QCOMPARE(frequency(listen(RATE)), 200); // the instrument of the song
        synth.silence();
        listen(RATE);
        QVERIFY(peak(listen(4800)) < 1e-4f);
        synth.sendKey(message(0x99, 60, 100), 1, time);
        QCOMPARE(frequency(listen(RATE)), 3000); // percussion
        synth.send(message(255, 0, 0, 1), time); // another song
        synth.silence();
        listen(RATE);
        synth.send(message(0xc9, 0, 0, 2), time);
        synth.send(message(0x99, 60, 100), time);
        QCOMPARE(frequency(listen(RATE)), 3000);
        synth.silence();
        listen(RATE);
        synth.sendKey(message(0x99, 60, 100), 1, time);
        QCOMPARE(frequency(listen(RATE)), 3000);
    }

    // whatever the moment at which they arrive, two notes are separated by the same time as in the song
    void startsNotesOnTime_data()
    {
        QTest::addColumn<int>("buffer");
        for (int buffer : {64, 128, 441, 1024}) QTest::addRow("%d", buffer) << buffer;
    }
    void startsNotesOnTime()
    {
        QFETCH(int, buffer);
        SynthOutput synth;
        synth.open(settings(all));
        QTRY_COMPARE(synth.state(), SynthOutput::Playing);
        listen(RATE / 2, buffer);
        for (const bool isClick : {true, false})
        {
            double earliest = 1e9, latest = 0;
            for (int i = 0; i < 50; i++)
            {
                const Time due = time - Time(i) * buffer * 1'000'000'000 / RATE / 50; // since the previous call
                const Time begin = time;
                if (isClick) synth.click(true, 1, due);
                else synth.send(message(0x90, 60, 100), due);
                const std::vector<float> samples = listen(4096, buffer);
                std::size_t start = 0;
                while (start < samples.size() && std::abs(samples[start]) < 1e-3f) start++;
                QVERIFY(start < samples.size());
                const double delay = double(begin - due) / 1e9 * RATE + double(start / 2);
                earliest = std::min(earliest, delay);
                latest = std::max(latest, delay);
                synth.silence();
                listen(RATE / 5, buffer);
            }
            QVERIFY2(latest - earliest <= (isClick ? 2 : 66), qPrintable(QString("%1 %2").arg(earliest).arg(latest))); // FluidSynth works by groups of 64
            QVERIFY2(latest <= buffer + 128, qPrintable(QString::number(latest)));
        }
    }

    // a bank that only has a piano does not make the other instruments silent
    void completesABankWithTheMainOne()
    {
        SynthOutput synth;
        synth.open(settings(all, piano));
        QTRY_COMPARE(synth.state(), SynthOutput::Playing);
        QVERIFY(synth.isTopBankRead());
        const auto play = [&](int channel, int program) {
            if (program >= 0) synth.send(message(0xc0 + channel, program, 0, 2), time);
            synth.send(message(0x90 + channel, 60, 100), time);
            const int result = frequency(listen(RATE));
            synth.silence();
            listen(RATE / 2);
            return result;
        };
        QCOMPARE(play(0, 0), 1000);
        QCOMPARE(play(1, 33), 200);
        QCOMPARE(play(2, 1), 1000); // the other acoustic piano
        QCOMPARE(play(9, -1), 3000);

        // the other bank, without stopping: the instruments are kept
        synth.open(settings(all));
        for (int i = 0; i < 500 && play(0, -1) != 500; i++) QTest::qWait(10);
        QCOMPARE(play(0, -1), 500);
        QCOMPARE(play(1, -1), 200);
        QCOMPARE(play(2, -1), 700);
        QCOMPARE(FakeAudio::source != nullptr, true);

        // a file that is not a bank
        synth.open(settings(all, __FILE__));
        QTest::qWait(300);
        QVERIFY(!synth.isTopBankRead());
        listen(4800);
        QCOMPARE(play(1, -1), 200);
        QCOMPARE(synth.state(), SynthOutput::Playing);
    }

    void withoutBank()
    {
        SynthOutput synth;
        synth.open(settings(dir.filePath("missing.sf2")));
        QTRY_COMPARE(synth.state(), SynthOutput::NoBank);
        synth.send(message(0x90, 60, 100), time);
        QCOMPARE(peak(listen(4800)), 0.f);
        synth.click(false, 1, time); // the metronome does not need it
        const float normal = peak(listen(4800));
        QVERIFY(normal > 0.1f);
        synth.click(false, 0.4f, time);
        const float soft = peak(listen(4800));
        synth.click(false, 1.7f, time);
        const float loud = peak(listen(4800));
        QVERIFY2(std::abs(soft / normal - 0.4f) < 0.05f && std::abs(loud / normal - 1.7f) < 0.05f, qPrintable(QString("%1 %2 %3").arg(soft).arg(normal).arg(loud)));
        synth.open(settings(all));
        QTRY_COMPARE(synth.state(), SynthOutput::Playing);
    }

    void comesBackWithTheDevice()
    {
        SynthOutput synth;
        synth.open(settings(all));
        QTRY_COMPARE(synth.state(), SynthOutput::Playing);
        synth.send(message(0xc0, 33, 0, 2), time);
        synth.send(message(0x90, 60, 100), time);
        listen(4800);

        FakeAudio::isPlugged = false;
        FakeAudio::isLost = true;
        QTRY_COMPARE(synth.state(), SynthOutput::NoDevice);
        QVERIFY(!synth.alive());
        synth.send(message(0xc1, 33, 0, 2), time); // the song goes on
        for (int i = 0; i < 20000; i++) synth.send(message(0x91, 60, 100), time);

        time += 1000 * ms;
        FakeAudio::isPlugged = true;
        FakeAudio::isLost = false;
        QTRY_COMPARE(synth.state(), SynthOutput::Playing);
        QVERIFY(synth.alive());
        listen(4800);
        QVERIFY(peak(listen(4800)) < 1e-4f); // the notes of before do not come back
        synth.send(message(0x90, 60, 100), time);
        QCOMPARE(frequency(listen(RATE)), 200);
        synth.silence();
        listen(RATE / 2);
        synth.send(message(0x91, 60, 100), time);
        QCOMPARE(frequency(listen(RATE)), 200);
    }

    // some systems do not tell that the device is gone: it only stops asking for sound
    void findsOutThatTheDeviceStopped()
    {
        SynthOutput synth;
        synth.open(settings(all));
        QTRY_COMPARE(synth.state(), SynthOutput::Playing);
        FakeAudio::isPlugged = false;
        QTRY_COMPARE(synth.state(), SynthOutput::NoDevice);
        FakeAudio::isPlugged = true;
        QTRY_COMPARE(synth.state(), SynthOutput::Playing);
    }

    void neverLeavesANoteOn()
    {
        SynthOutput synth;
        synth.open(settings(all));
        QTRY_COMPARE(synth.state(), SynthOutput::Playing);
        listen(4800);
        for (int i = 0; i < 10000; i++) synth.send(message(0x90 + i % 9, i % 128, 100), time); // too many
        for (int i = 0; i < 10000; i++) synth.send(message(0x80 + i % 9, i % 128), time);
        listen(4800);
        QVERIFY(peak(listen(4800)) < 1e-4f);

        synth.send(message(0x90, 60, 100), time - 1000 * ms); // too late, after the system was busy
        QVERIFY(peak(listen(4800)) < 1e-4f);
    }

    void doesNotSaturate()
    {
        SynthOutput synth;
        synth.open(settings(all));
        QTRY_COMPARE(synth.state(), SynthOutput::Playing);
        for (int channel = 0; channel < 9; channel++)
            for (int note = 40; note < 80; note++) synth.send(message(0x90 + channel, note, 127), time);
        const float loudest = peak(listen(RATE));
        QVERIFY2(loudest > 0.5f && loudest <= 1.f, qPrintable(QString::number(loudest)));
        synth.silence();
        listen(RATE * 2);
        synth.send(message(0x90, 60, 100), time); // the volume comes back
        QVERIFY(peak(listen(4800)) > 0.05f);
    }

    void reverberation()
    {
        SynthOutput synth;
        SynthOutput::Settings wanted = settings(all);
        wanted.reverb = 60;
        synth.open(wanted);
        QTRY_COMPARE(synth.state(), SynthOutput::Playing);
        const auto tail = [&]() {
            synth.send(message(0x90, 60, 100), time);
            listen(RATE / 2);
            synth.send(message(0x80, 60), time);
            listen(4800);
            const float result = peak(listen(2400));
            listen(RATE * 4);
            return result;
        };
        const float withReverb = tail();
        wanted.reverb = 0;
        synth.open(wanted);
        const float without = tail();
        QVERIFY2(withReverb > 1e-3f && without < 1e-4f, qPrintable(QString("%1 %2").arg(withReverb).arg(without)));
    }

    void changesTheBuffer()
    {
        SynthOutput synth;
        SynthOutput::Settings wanted = settings(all);
        synth.open(wanted);
        QTRY_COMPARE(synth.state(), SynthOutput::Playing);
        wanted.bufferSize = 512;
        synth.open(wanted);
        QTRY_COMPARE(FakeAudio::bufferSize.load(), 512);
        QTRY_VERIFY(FakeAudio::source != nullptr);
        listen(4800);
        synth.send(message(0x90, 60, 100), time);
        QCOMPARE(frequency(listen(RATE)), 500);
        QVERIFY(synth.latency() > 0);
    }

    void stopsAtAnyMoment()
    {
        for (int i = 0; i < 50; i++)
        {
            SynthOutput synth;
            synth.open(settings(all, i % 2 ? piano : QString()));
            if (i % 3 == 0) QTest::qWait(i % 7);
            if (i % 5 == 0) synth.close();
            if (i % 4 == 0) synth.open(settings(piano));
        }
        QVERIFY(!FakeAudio::source);
    }
};

QTEST_GUILESS_MAIN(TestSynth)
#include "tst_synth.moc"
