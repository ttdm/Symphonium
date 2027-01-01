// The preferences window: MIDI devices, display, colors. Every change is applied immediately.

#ifndef PREFERENCES_H
#define PREFERENCES_H

#include <QDialog>

#include <functional>

class GameManager;
class QAction;
class QColorDialog;
class QComboBox;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

class Preferences : public QDialog
{
    Q_OBJECT
public:
    Preferences(GameManager &manager, const QList<QAction *> &displayActions, const QList<QAction *> &effects, QWidget *parent = nullptr);

    enum Section { Midi, Display, Colors };
    void showSection(Section section);
    void updateEffect(); // after a choice in the menu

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
    QList<QAction *> effects;
    QScrollArea *scroll;
    QVBoxLayout *content;
    QList<QWidget *> sections;
    QComboBox *inputs, *outputs, *effectCombo;
    QColorDialog *colorDialog = nullptr;
    QList<std::pair<QPushButton *, std::function<QColor &()>>> swatches;
};

#endif // PREFERENCES_H
