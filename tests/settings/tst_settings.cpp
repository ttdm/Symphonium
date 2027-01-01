// Saving and loading the settings
#include "testsupport.h"

class TestSettings : public QObject
{
    Q_OBJECT

    QScopedPointer<Sandbox> sandbox;

private slots:
    void init() { sandbox.reset(new Sandbox); }
    void cleanup() { sandbox.reset(); }

    void doNotDependOnTheCurrentFolder()
    {
        GameOptions saved;
        saved.timeB4Restart = 12;
        QVERIFY(saved.saveConfig());
        QVERIFY(!QFile::exists("settings.ini"));
        QDir().mkdir("elsewhere");
        QVERIFY(QDir::setCurrent("elsewhere"));
        GameOptions loaded;
        loaded.loadConfig();
        QCOMPARE(loaded.timeB4Restart, 12.0);
    }

    void fromVersion1_0AreImportedOnce()
    {
        {
            QSettings old("settings.ini", QSettings::IniFormat);
            old.setValue("timeB4Restart", 7.5);
            old.setValue("MIDIinPortName", "My piano");
        }
        GameOptions first;
        first.loadConfig();
        QCOMPARE(first.timeB4Restart, 7.5);
        QVERIFY(QFile::exists("settings.ini")); // the original is kept
        first.timeB4Restart = 3;
        QVERIFY(first.saveConfig());
        GameOptions second;
        second.loadConfig();
        QCOMPARE(second.timeB4Restart, 3.0); // not imported twice
        QCOMPARE(second.MIDIinPortName, QString("My piano"));
    }

    void colorsKeepTheirTransparency()
    {
        GameOptions saved;
        saved.backgroundColor = QColor(1, 2, 3, 100);
        saved.keyboardNoteColor = QColor(4, 5, 6, 110);
        saved.MIDINoteColors[2] = QColor(7, 8, 9, 120);
        saved.saveConfig();
        GameOptions loaded;
        loaded.loadConfig();
        QCOMPARE(loaded.backgroundColor, QColor(1, 2, 3, 100));
        QCOMPARE(loaded.keyboardNoteColor, QColor(4, 5, 6, 110));
        QCOMPARE(loaded.MIDINoteColors[2], QColor(7, 8, 9, 120));
    }

    void channelsAreNotSeparatedByDefault()
    {
        GameOptions options;
        options.loadConfig();
        QVERIFY(!options.separateChannels()); // some digital pianos only play the first channel
        options.separateChannelsChoice = true;
        QVERIFY(options.saveConfig());
        GameOptions loaded;
        loaded.loadConfig();
        QVERIFY(loaded.separateChannels());
    }

    void separateChannelsFollowTheInstrumentUntilChosen()
    {
        GameOptions options;
        for (const char *instrument : {"bass4", "guitar"}) { options.instrument = instrument; QVERIFY(options.separateChannels()); }
        QVERIFY(options.saveConfig()); // saving is not choosing
        GameOptions loaded;
        loaded.loadConfig();
        QVERIFY(loaded.separateChannels());
        loaded.instrument = "piano";
        QVERIFY(!loaded.separateChannels());

        for (const bool choice : {false, true})
        {
            loaded.separateChannelsChoice = choice;
            QVERIFY(loaded.saveConfig());
            GameOptions chosen;
            chosen.loadConfig();
            for (const char *instrument : {"piano", "bass4"}) { chosen.instrument = instrument; QCOMPARE(chosen.separateChannels(), choice); }
        }
    }

    void defaultTrackColorsAreDifferent()
    {
        const GameOptions options;
        std::set<QRgb> colors;
        for (const QColor &color : options.MIDINoteColors) colors.insert(color.rgb());
        QCOMPARE(colors.size(), size_t(9));
    }

    void oldDefaultTrackColorsAreReplaced()
    {
        const QColor oldBlue(0x31, 0x8C, 0xE7);
        GameOptions saved;
        saved.MIDINoteColors.fill(oldBlue); // saved by version 1.0, even if the user never chose a color
        QVERIFY(saved.saveConfig());
        GameOptions loaded;
        loaded.loadConfig();
        QCOMPARE(loaded.MIDINoteColors, GameOptions().MIDINoteColors);

        saved.MIDINoteColors[1] = Qt::white; // one color was chosen: keep them all
        QVERIFY(saved.saveConfig());
        loaded.loadConfig();
        QCOMPARE(loaded.MIDINoteColors, saved.MIDINoteColors);
    }

    void tooManyColorsAreIgnored()
    {
        GameOptions saved;
        for (int i = 0; i < 50; i++) saved.MIDINoteColors << QColor(1, 2, 3);
        saved.saveConfig();
        GameOptions loaded;
        loaded.loadConfig();
        QCOMPARE(loaded.MIDINoteColors.size(), 9);
    }

    void saveFailureIsReported()
    {
        const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
        QVERIFY(QDir().mkpath(config));
        QFile blocker(config + "/symphonium"); // a file where the folder should be
        QVERIFY(blocker.open(QIODevice::WriteOnly));
        blocker.close();
        GameOptions options;
        const bool saved = options.saveConfig();
        blocker.remove();
        QVERIFY(!saved);
    }
};

QTEST_MAIN(TestSettings)
#include "tst_settings.moc"
