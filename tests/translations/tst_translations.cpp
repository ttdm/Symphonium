// The languages: choice, embedded files, and translations that are missing or broken
#include "testsupport.h"

#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QXmlStreamReader>

#include "language.h"
#include "symphonium.h"

class TestTranslations : public QObject
{
    Q_OBJECT

    struct Text { QString translation; bool finished = false; };
    using Texts = QMap<QString, Text>; // by "context|comment|source"

    static Texts read(const QString &path)
    {
        Texts texts;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) return texts;
        QXmlStreamReader xml(&file);
        QString context, source, comment;
        while (!xml.atEnd())
        {
            if (xml.readNext() != QXmlStreamReader::StartElement) continue;
            if (xml.name() == QLatin1String("message")) comment.clear();
            if (xml.name() == QLatin1String("name")) context = xml.readElementText();
            else if (xml.name() == QLatin1String("source")) source = xml.readElementText();
            else if (xml.name() == QLatin1String("comment")) comment = xml.readElementText();
            else if (xml.name() == QLatin1String("translation"))
            {
                const bool finished = !xml.attributes().hasAttribute("type");
                texts[context + "|" + comment + "|" + source] = {xml.readElementText(), finished};
            }
        }
        return texts;
    }
    static QString tsFile(const QString &code) { return SOURCE_FOLDER "/translations/symphonium_" + code + ".ts"; }
    static QStringList placeholders(const QString &text) // "%1", but not the "%100" of the Turkish
    {
        static const QRegularExpression expression("%[1-9](?!\\d)");
        QStringList found;
        for (const QRegularExpressionMatch &match : expression.globalMatch(text)) found << match.captured();
        found.sort();
        return found;
    }
    static void removeTranslators()
    {
        for (QTranslator *translator : qApp->findChildren<QTranslator *>()) delete translator;
    }
    static void allLanguages()
    {
        QTest::addColumn<QString>("code");
        for (const Language::Info &info : Language::all()) if (info.code != "en") QTest::newRow(qPrintable(info.code)) << info.code;
    }

private slots:
    void cleanup() { removeTranslators(); }

    void bestLanguage_data()
    {
        QTest::addColumn<QStringList>("wanted");
        QTest::addColumn<QString>("expected");
        QTest::newRow("exact") << QStringList{"fr"} << "fr";
        QTest::newRow("other country") << QStringList{"fr-CA"} << "fr";
        QTest::newRow("Portugal") << QStringList{"pt-PT"} << "pt_BR";
        QTest::newRow("simplified Chinese") << QStringList{"zh-Hans-CN"} << "zh_CN";
        QTest::newRow("traditional Chinese") << QStringList{"zh-TW"} << "en";
        QTest::newRow("second choice") << QStringList{"sv-SE", "de-DE"} << "de";
        QTest::newRow("English first") << QStringList{"en-GB", "de-DE"} << "en";
        QTest::newRow("unknown") << QStringList{"sv-SE"} << "en";
        QTest::newRow("no language") << QStringList{"C"} << "en";
    }
    void bestLanguage()
    {
        QFETCH(QStringList, wanted);
        QFETCH(QString, expected);
        QCOMPARE(Language::best(wanted), expected);
    }

    void everyTextIsTranslated_data() { allLanguages(); }
    void everyTextIsTranslated()
    {
        QFETCH(QString, code);
        const Texts texts = read(tsFile(code));
        QVERIFY(!texts.isEmpty());
        for (auto text = texts.begin(); text != texts.end(); ++text)
        {
            QVERIFY2(text->finished && !text->translation.isEmpty(), qPrintable(text.key()));
            QVERIFY2(placeholders(text->translation) == placeholders(text.key().section('|', 2)), qPrintable(text.key()));
        }
    }

    // A text was added or changed in the code without running lupdate
    void filesAreUpToDate()
    {
        const QString lupdate = QStandardPaths::findExecutable("lupdate", {QLibraryInfo::path(QLibraryInfo::BinariesPath)});
        if (lupdate.isEmpty()) QSKIP("lupdate not found");
        QTemporaryDir folder;
        const QString fresh = folder.filePath("fresh.ts");
        QProcess process;
        process.start(lupdate, {SOURCE_FOLDER "/src", "-ts", fresh});
        QVERIFY(process.waitForFinished(60000));
        QCOMPARE(process.exitCode(), 0);
        const QStringList expected = read(fresh).keys();
        QVERIFY(!expected.isEmpty());
        for (const Language::Info &info : Language::all()) if (info.code != "en") QCOMPARE(read(tsFile(info.code)).keys(), expected);
    }

    void areUsedByTheWindow_data() { allLanguages(); }
    void areUsedByTheWindow()
    {
        QFETCH(QString, code);
        Sandbox sandbox;
        Language::install(*qApp, code);
        QCOMPARE(qApp->findChildren<QTranslator *>().size(), 2); // ours and the one of Qt
        QVERIFY(QCoreApplication::translate("QColorDialog", "&Basic colors") != "&Basic colors");

        Symphonium window;
        const Texts texts = read(tsFile(code));
        QCOMPARE(window.findChild<QPushButton *>("loop")->text(), texts["Symphonium||Loop"].translation);
        QCOMPARE(window.findChild<QAction *>("actionStop")->text(), texts["Symphonium||Stop"].translation);
        QCOMPARE(window.findChild<QAction *>("actionStop")->shortcut(), QKeySequence(Qt::Key_S)); // the same in every language
        QCOMPARE(window.findChild<QSpinBox *>("speed")->text(), texts["Symphonium||Speed %1%"].translation.replace("%1", "100"));
    }

    void isChosenInThePreferences()
    {
        Sandbox sandbox;
        {
            Symphonium window;
            window.findChild<QAction *>("actionPreferences")->trigger();
            QComboBox *combo = window.findChild<QComboBox *>("language");
            QCOMPARE(combo->currentData().toString(), QString()); // the one of the system
            QCOMPARE(combo->count(), Language::all().size() + 1);
            combo->setCurrentIndex(combo->findData("fr"));
            emit combo->activated(combo->currentIndex());
            window.close(); // saves the settings
        }
        GameOptions options;
        options.loadConfig();
        QCOMPARE(options.language, QString("fr"));
    }
};

QTEST_MAIN(TestTranslations)
#include "tst_translations.moc"
