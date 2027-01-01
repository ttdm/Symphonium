#include "gameoptions.h"
#include "language.h"
#include "soundbanks.h"
#include "synthoutput.h"
#include "symphonium.h"
#include "theme.h"

#include <QApplication>
#include <QSslSocket>
#include <QTimer>

#include <cstdio>

// "--self-test [screenshot.png]": start, close any message box, run for 3 s, save a
// screenshot of the window and quit. Used by the CI to check that the packaged app launches,
// and that it has what its sound needs.
static int selfTest(QApplication &app, const QString &screenshotPath)
{
    if (!SynthOutput::canPlay(SoundBanks::mainBank().toStdString()))
    {
        std::fputs("The sound bank is missing, or the synthesizer does not work\n", stderr);
        return 1;
    }
    if (!QSslSocket::supportsSsl()) // needed to download the other banks
    {
        std::fputs("Secure connections are not available\n", stderr);
        return 1;
    }

    QTimer dialogCloser;
    QObject::connect(&dialogCloser, &QTimer::timeout, []() {
        if (QWidget *dialog = QApplication::activeModalWidget()) dialog->close();
    });
    dialogCloser.start(100); // message boxes may already open in the constructor below

    Symphonium w;
    w.show();
    QTimer::singleShot(3000, &w, [&]() {
        const bool ok = screenshotPath.isEmpty() || w.grab().save(screenshotPath);
        app.exit(ok ? 0 : 1); // not quit() : it would save the settings
    });
    return app.exec();
}

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    a.setApplicationVersion(APP_VERSION);
    Theme::apply(a);
    {
        GameOptions options;
        options.loadConfig();
        Language::install(a, options.language);
    }
    const QStringList args = a.arguments();
    if (args.value(1) == "--self-test") return selfTest(a, args.value(2));

    Symphonium w;
    w.show();
    return a.exec();
}
