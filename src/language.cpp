#include "language.h"

#include <QCoreApplication>
#include <QLocale>
#include <QTranslator>

#include <algorithm>

const QList<Language::Info> &Language::all()
{
    static const QList<Info> languages = {
        {"en", "English"},
        {"de", "Deutsch"},
        {"es", "Español"},
        {"fr", "Français"},
        {"id", "Bahasa Indonesia"},
        {"it", "Italiano"},
        {"pl", "Polski"},
        {"pt_BR", "Português (Brasil)"},
        {"tr", "Türkçe"},
        {"vi", "Tiếng Việt"},
        {"ru", "Русский"},
        {"ja", "日本語"},
        {"ko", "한국어"},
        {"zh_CN", "简体中文"},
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
