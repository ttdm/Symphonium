// The preferences window: MIDI devices, built-in sound, display, colors. Every change is applied immediately.

#ifndef PREFERENCES_H
#define PREFERENCES_H

#include <QDialog>

#include <functional>

class GameManager;
class SoundBankDownload;
class QAction;
class QColorDialog;
class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QScrollArea;
class QSlider;
class QVBoxLayout;

class Preferences : public QDialog
{
    Q_OBJECT
public:
    Preferences(GameManager &manager, const QList<QAction *> &displayActions, QWidget *parent = nullptr);

    enum Section { Midi, Sound, Display, Colors };
    void showSection(Section section);
    void updateSeparateChannels(); //it depends on the instrument until the user chooses

signals:
    void devicesChanged();
    void colorsChanged();

private:
    QWidget *addSection(const QString &title);
    void fillDevices();
    void connectDevices();
    QComboBox *addChoice(QWidget *section, const QString &name, const char *id, const QList<std::pair<QString, int>> &choices, int &option);
    void addBanks(QWidget *section);
    void fillBanks();
    void chooseBank(const QString &choice);
    void chooseBankFile();
    void downloadOrDelete(const QString &bank);
    void addColor(QWidget *section, const QString &name, std::function<QColor &()> color);
    void updateSwatches();
    void chooseColor(const QString &name, std::function<QColor &()> color);

    GameManager &manager;
    QScrollArea *scroll;
    QVBoxLayout *content;
    QList<QWidget *> sections;
    QComboBox *inputs, *outputs;
    QCheckBox *forwardKeyboard, *separateChannels;
    QSlider *keyboardVolume;
    QComboBox *bankChoice;
    SoundBankDownload *download;
    QLabel *bankMessage;
    QList<std::pair<QString, QPushButton *>> bankButtons; //by id of the bank
    QColorDialog *colorDialog = nullptr;
    QList<std::pair<QPushButton *, std::function<QColor &()>>> swatches;
};

#endif // PREFERENCES_H
