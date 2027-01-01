// The language of the interface: the one of the system, or the one chosen in the preferences.
// To add one: add it to all() and to translations/translations.pri, then run lupdate (see the README).

#ifndef LANGUAGE_H
#define LANGUAGE_H

#include <QList>
#include <QString>
#include <QStringList>

class QCoreApplication;

namespace Language
{
    struct Info { QString code, name; }; //the name is in the language itself

    const QList<Info> &all();
    QString best(const QStringList &wanted); //the first one that we have ("fr-CA" gives "fr"), or English
    void install(QCoreApplication &app, const QString &code); //before creating the widgets. An empty or unknown code: the language of the system
}

#endif // LANGUAGE_H
