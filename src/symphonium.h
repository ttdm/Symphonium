#ifndef SYMPHONIUM_H
#define SYMPHONIUM_H

#include <QHash>
#include <QMainWindow>

#include <functional>

#include "displayarea.h"
#include "gamemanager.h"

QT_BEGIN_NAMESPACE
namespace Ui { class Symphonium; }
QT_END_NAMESPACE

class DisplayStudio;
class ElidedLabel;
class LibraryPanel;
class MessageBar;
class Preferences;
class ReviewPanel;
class SeekBar;
class QButtonGroup;
class QComboBox;
class QFrame;
class QLabel;
class QPushButton;
class QSlider;
class QSpinBox;
class QSplitter;
class QTimeEdit;
class QTimer;
class QToolButton;

class Symphonium : public QMainWindow
{
    Q_OBJECT

public:
    Symphonium(QWidget *parent = nullptr);
    ~Symphonium();

private slots:
    //main slot, executed every few ms.
    void update();

    void on_actionAdd_File_To_Lib_triggered();
    void on_actionAdd_Folder_To_Lib_triggered();
    void on_actionselect_MIDI_device_triggered();
    void on_actionPreferences_triggered();

    void on_actionPlay_Pause_triggered();
    void on_actionStop_triggered();
    void on_actionSkip_Fwd_triggered();
    void on_actionSkip_Back_triggered();

    void on_actionLibrary_Panel_toggled(bool checked);
    void on_actionFull_Screen_triggered(bool checked);
    void on_actionShow_Measures_toggled(bool checked);
    void on_actionShow_Octaves_toggled(bool checked);
    void on_actionColors_triggered();
    void on_actionOnline_FAQ_triggered();
    void on_actionAbout_triggered();

protected:
    void closeEvent(QCloseEvent *event) override;
    void changeEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    QWidget *createTopBar();
    QWidget *createPlayBar();
    QWidget *createBottomBar();
    QFrame *createSettingsPanel();
    void createWelcome();
    QToolButton *toolButton(QAction *action, int icon, const QString &name);

    void connectDevices();
    void selectSong(const QString &path);
    void selectMode(int mode);
    void showMode();
    void forgetReviewMessages();
    void takeReviewed(); // by the manager
    void replay(double begin, double end);
    void selectTrack(int track); // 0 : all of them
    void moveTo(int position);   // of the seek bar
    void setLoop();              // from the button and the two times
    void fillTracks();
    void chooseTrack(); // the one of the instrument
    void updateWelcome();
    void openStudio(bool on);
    void updateSidePanel(); // the library, or the display studio
    void updateMidiStatus();
    void updateMetronome(); // its button: only for the songs with measures
    void checkSound();
    SynthOutput::State soundState = SynthOutput::Off; // the last one that was told to the user
    void updateVolumeSlider();
    void showMessage(const QString &text, const QString &actionText = QString(), std::function<void()> action = {});
    void showPreferences(int section);
    void save();

    Ui::Symphonium *ui;
    GameManager manager;

    QFrame *topBar, *playBar, *bottomBar, *settingsPanel;
    MessageBar *messages;
    QSplitter *splitter = nullptr; // null until the window is created
    LibraryPanel *library;
    DisplayStudio *studio;
    DisplayArea *displayArea;
    ReviewPanel *reviewPanel;
    Preferences *preferences = nullptr; // created when it is needed

    ElidedLabel *title, *composer;
    QButtonGroup *modes;
    QComboBox *tracks;
    QToolButton *playButton, *settingsButton;
    SeekBar *slider;
    QSpinBox *speed;
    QHash<QString, int> speeds; // of each song, until the application is closed
    QString song; // the selected one
    QSlider *volumeSlider;
    QLabel *time;
    QToolButton *metronomeVolume;
    QPushButton *displayButton, *loopButton, *metronome, *midiStatus;
    QTimeEdit *loopBegin, *loopEnd;

    QWidget *welcome;
    QLabel *welcomeText;
    QPushButton *welcomeButton;

    QTimer *saveTimer;
    bool isPlayShown = false; // what the play button shows
    bool saveFailed = false;
};

#endif // SYMPHONIUM_H
