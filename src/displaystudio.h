// The panel where the user chooses how the neck is drawn. It takes the place of the library, next to the real display:
// a passage is repeated there while the song is not playing, to see each change at once.

#ifndef DISPLAYSTUDIO_H
#define DISPLAYSTUDIO_H

#include <QElapsedTimer>
#include <QScrollArea>

#include <functional>
#include <vector>

#include "gamemanager.h"
#include "songnotes.h"

class DisplayArea;
class QLabel;
class QVBoxLayout;

class DisplayStudio : public QScrollArea
{
    Q_OBJECT
public:
    explicit DisplayStudio(GameManager &manager);
    void refresh(); // from the options
    void showDemo(DisplayArea &display); // after each DisplayArea::getParamsFromManager()

signals:
    void visibleTimeChosen(double seconds); // it is also in the settings
    void closed();

protected:
    void showEvent(QShowEvent *event) override;

private:
    void addRow(const QString &name, QWidget *widget, QLabel *value = nullptr);
    void addChoice(const QString &name, const char *id, const QList<std::pair<QString, int>> &choices, std::function<int()> get, std::function<void(int)> set);
    void addSlider(const QString &name, const char *id, int min, int max, std::function<int()> get, std::function<void(int)> set, std::function<QString(int)> text);
    void addStyles();
    void changed();
    NeckStyle &style();
    void findPassage();

    GameManager &manager;
    QVBoxLayout *content;
    std::vector<std::function<void()>> refreshers;

    // What is repeated
    QElapsedTimer clock;
    SharedNotes example, songNotes; // songNotes: the passage was found in them
    std::vector<Measure> exampleMeasures;
    int track = -1;
    double songTime = -1, begin = 0, length = 0; // length 0: nothing to play here, show the example
};

#endif // DISPLAYSTUDIO_H
