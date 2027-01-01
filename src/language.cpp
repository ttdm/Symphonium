#include "language.h"

#include <QCoreApplication>
#include <QLocale>
#include <QTranslator>

#include <algorithm>

const QList<Language::Info> &Language::all()
{
    //(AI): translated by an AI and not checked by a person yet
    static const QList<Info> languages = {
        {"en", "English"},
        {"de", "Deutsch (AI)"},
        {"es", "Español (AI)"},
        {"fr", "Français"},
        {"id", "Bahasa Indonesia (AI)"},
        {"it", "Italiano (AI)"},
        {"pl", "Polski (AI)"},
        {"pt_BR", "Português (Brasil) (AI)"},
        {"tr", "Türkçe (AI)"},
        {"vi", "Tiếng Việt (AI)"},
        {"ru", "Русский (AI)"},
        {"ja", "日本語 (AI)"},
        {"ko", "한국어 (AI)"},
        {"zh_CN", "简体中文 (AI)"},
    };
    return languages;
}

QString Language::best(const QStringList &wanted)
{
    for (const QString &name : wanted)
    {
        const QLocale locale(name);
        for (const Info &info : all())
        {
            const QLocale ours(info.code);
            //the script: someone who reads traditional Chinese did not ask for simplified Chinese
            if (ours.language() == locale.language() && ours.script() == locale.script()) return info.code;
        }
    }
    return "en";
}

void Language::install(QCoreApplication &app, const QString &code)
{
    const bool isKnown = std::any_of(all().begin(), all().end(), [&](const Info &info) { return info.code == code; });
    const QString language = isKnown ? code : best(QLocale::system().uiLanguages());
    if (language == "en") return; //the language of the source code

    //ours, then the texts of Qt (buttons of the dialogs, choice of a color)
    for (const char *file : {"symphonium_", "qtbase_"})
    {
        QTranslator *translator = new QTranslator(&app);
        if (translator->load(":/i18n/" + QString(file) + language + ".qm")) app.installTranslator(translator);
        else delete translator;
    }
}
