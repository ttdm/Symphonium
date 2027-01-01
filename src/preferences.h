// The preferences window: MIDI devices, display, colors. Every change is applied immediately.

#ifndef PREFERENCES_H
#define PREFERENCES_H

#include <QDialog>

#include <functional>

class GameManager;
class QAction;
class QColorDialog;
class QCheckBox;
class QComboBox;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

class Preferences : public QDialog
{
    Q_OBJECT
public:
    Preferences(GameManager &manager, const QList<QAction *> &displayActions, QWidget *parent = nullptr);

    enum Section { Midi, Display, Colors };
    void showSection(Section section);
    void updateSeparateChannels(); //it depends on the instrument until the user chooses

signals:
    void devicesChanged();
    void colorsChanged();

private:
    QWidget *addSection(const QString &title);
    void fillDevices();
    void connectDevices();
    void addColor(QWidget *section, const QString &name, std::function<QColor &()> color);
    void updateSwatches();
    void chooseColor(const QString &name, std::function<QColor &()> color);

    GameManager &manager;
    QScrollArea *scroll;
    QVBoxLayout *content;
    QList<QWidget *> sections;
    QComboBox *inputs, *outputs;
    QCheckBox *separateChannels;
    QColorDialog *colorDialog = nullptr;
    QList<std::pair<QPushButton *, std::function<QColor &()>>> swatches;
};

#endif // PREFERENCES_H
