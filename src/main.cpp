#include "audio/AudioEngine.h"
#include "audio/DecodeManager.h"
#include "audio/VirtualMic.h"
#include "core/Settings.h"
#include "core/SoundLibrary.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"

#include <cstdio>

#include <KAboutData>
#include <KLocalizedString>

#include <QApplication>
#include <QDir>
#include <QLibraryInfo>
#include <QLocale>
#include <QLockFile>
#include <QMessageBox>
#include <QStandardPaths>
#include <QTranslator>

namespace {

/// Load the interface translation for `code`, or for the system locale
/// when `code` is empty.
///
/// Two translators, not one. `pipecast_*.qm` covers our own strings;
/// `qtbase_*.qm` covers what Qt itself draws — the buttons inside
/// QMessageBox, the file dialog, the standard context menus. Without the
/// second one a Russian program answers questions with an English "Yes",
/// which looks like a half-finished translation because it is one.
///
/// Both translators are installed for the whole run and outlive nothing:
/// they are owned by the application object, so Qt takes them down last.
void installTranslations(QApplication &app, const QString &code)
{
    const QLocale locale = code.isEmpty() ? QLocale::system() : QLocale(code);

    // English is the source language, so there is no pipecast_en.qm to
    // load — the strings in the code are already the answer.
    auto *ours = new QTranslator(&app);
    if (ours->load(locale, QStringLiteral("pipecast"), QStringLiteral("_"),
                   QStringLiteral(":/i18n"))) {
        app.installTranslator(ours);
    }

    auto *qt = new QTranslator(&app);
    if (qt->load(locale, QStringLiteral("qtbase"), QStringLiteral("_"),
                 QLibraryInfo::path(QLibraryInfo::TranslationsPath))) {
        app.installTranslator(qt);
    }
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);

    // Settings come before everything else because the language lives in
    // them, and the language has to be in place before the first window —
    // including the "already running" one below.
    sp::Settings settings;
    installTranslations(app, settings.language());

    // One copy at a time.
    //
    // Two running copies both connect to the microphone sink and both
    // create a broadcast bus: sounds double up and the person on the
    // other end hears an echo. That is impossible to diagnose from the
    // outside — it looks like broken audio, not like a second copy.
    //
    // QLockFile survives a crash too: if the process died without
    // removing the file, the lock is released automatically once the pid
    // behind it is gone.
    const QString runtimeDir =
        QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    QDir().mkpath(runtimeDir);
    QLockFile lock(runtimeDir + QStringLiteral("/pipecast.lock"));
    lock.setStaleLockTime(0);

    if (!lock.tryLock(100)) {
        // Say it in the terminal as well: a Pipecast started from a
        // console should explain the refusal where it is being read, not
        // only in a window.
        //
        // fputs specifically, not qWarning: under KDE qWarning output
        // goes to the system journal and never reaches the terminal —
        // checked, nothing there.
        std::fputs(qUtf8Printable(QCoreApplication::translate(
                       "main", "Pipecast is already running — a second copy is not needed.")),
                   stderr);
        std::fputs("\n", stderr);
        QMessageBox::information(
            nullptr, QStringLiteral("Pipecast"),
            QCoreApplication::translate("main",
                "Pipecast is already running.\n\n"
                "A second copy cannot work: both would connect to the virtual "
                "microphone, and the person on the other end would hear everything twice."));
        return 0;
    }

    KLocalizedString::setApplicationDomain("pipecast");

    KAboutData about(QStringLiteral("pipecast"),
                     QStringLiteral("Pipecast"),
                     QStringLiteral("0.1.0"),
                     QCoreApplication::translate(
                         "main",
                         "Sounds into your microphone, and system audio on the air.\n"
                         "The virtual microphone runs as its own service and stays "
                         "in place when the program is closed."),
                     KAboutLicense::GPL_V3);
    KAboutData::setApplicationData(about);

    QApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral("pipecast")));

    // The scheme is picked before the styles: the sheet is built around
    // its colour.
    sp::Theme::setScheme(settings.colorScheme());
    app.setStyleSheet(sp::Theme::applicationStyleSheet());
    app.setPalette(sp::Theme::tunedPalette(app.palette()));

    sp::SoundLibrary library;
    library.setRootPath(settings.soundFolder());

    sp::DecodeManager decoder(size_t(settings.memoryBudgetMb()) * 1024 * 1024);

    sp::VirtualMic virtualMic;
    const bool micPresent = virtualMic.check() == sp::VirtualMic::Status::Ready
                         || virtualMic.lastStatus() == sp::VirtualMic::Status::NoPassthrough;

    sp::AudioEngine engine;
    std::string engineError;
    const bool engineOk = engine.start(micPresent, &engineError);


    sp::MainWindow window(&settings, &library, &engine, &decoder, &virtualMic);
    window.show();

    if (!engineOk) {
        QMessageBox::critical(&window, QObject::tr("Audio unavailable"),
            QObject::tr("The audio engine failed to start:\n%1\n\n"
                        "Check that PipeWire is running: systemctl --user status pipewire")
                .arg(QString::fromStdString(engineError)));
    }

    // There is deliberately no microphone status polling here.
    //
    // There used to be a four-second timer: it ran pactl and asked whether
    // the microphone was still alive. But the state of the microphone is
    // the state of the audio graph, and PipeWireGraph already watches the
    // graph and reports changes on its own. MainWindow recomputes the
    // status from its signal, and does it more precisely: not four seconds
    // after the breakage, but at the same instant.

    // Hotkeys are registered after the window is shown: the portal may
    // want to show a confirmation dialog, and it needs a live interface.

    const int result = app.exec();

    // Teardown order matters: silence the audio first, release the data after.
    engine.stop();
    library.save();

    return result;
}
