// List of the songs, grouped by folder. The library itself is stored in GameOptions.

#ifndef LIBRARYPANEL_H
#define LIBRARYPANEL_H

#include <QHash>
#include <QWidget>

#include <functional>

#include "gameoptions.h"

class QLineEdit;
class QTreeWidget;
class QTreeWidgetItem;

class LibraryPanel : public QWidget
{
    Q_OBJECT
public:
    explicit LibraryPanel(GameOptions &options, QWidget *parent = nullptr);

    void reload(bool reportProblems = false); // from the options
    void addFiles(const QStringList &files);
    void addFolder(const QString &folder);
    bool isEmpty() const;

    // "Bach - Minuet in G Major.mid" : Minuet in G Major, by Bach
    static QString songTitle(const QString &path);
    static QString songComposer(const QString &path); // empty if unknown

public slots:
    void chooseFiles();
    void chooseFolder();

signals:
    void songSelected(const QString &path); // empty if the selected song was removed
    void contentChanged();
    void message(const QString &text, const QString &actionText = QString(), std::function<void()> action = {});

private:
    double durationOf(const QString &path); // -1 if it is not a valid MIDI file
    QTreeWidgetItem *addGroup(const QString &name, const QString &folder);
    void addSong(QTreeWidgetItem *group, const QString &path);
    void filter(const QString &text);
    void removeItem(QTreeWidgetItem *item);
    void showMenu(const QPoint &position);

    GameOptions &options;
    QLineEdit *search;
    QTreeWidget *tree;
    QString selectedSong;
    QHash<QString, double> durations; // of the files already read
};

#endif // LIBRARYPANEL_H
