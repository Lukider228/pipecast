#include "audio/AudioEngine.h"
#include "audio/DecodeManager.h"
#include "audio/PipeWireGraph.h"
#include "audio/VirtualMic.h"
#include "core/Autostart.h"
#include "core/Settings.h"
#include "core/SingleInstance.h"
#include "core/SoundLibrary.h"
#include "ui/Icons.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"

#include <cstdio>
#include <malloc.h>
#include <unistd.h>

#include <KAboutData>
#include <KLocalizedString>

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QLibraryInfo>
#include <QLocale>
#include <QLockFile>
#include <QMessageBox>
#include <QStandardPaths>
#include <QTimer>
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

/// Large blocks come straight from the system and go straight back to it.
///
/// That is what the C library does at the start, too. But as soon as one is
/// freed it takes blocks of that size for something ordinary and keeps them to
/// itself: after an evening of sounds and pictures of the window it was holding
/// ninety megabytes with nothing in them.
void giveMemoryBack()
{
#ifdef __GLIBC__
    mallopt(M_MMAP_THRESHOLD, 512 * 1024);
    mallopt(M_TRIM_THRESHOLD, 4 * 1024 * 1024);
#endif
}

/// Given to the version that comes after an update.
constexpr const char *kUpdatedOption = "updated";

/// The program from its start to its end. `program`: the file it lies in, for the
/// case that something else is to be found there afterwards.
int run(int argc, char **argv, QByteArray *program)
{
    QApplication app(argc, argv);
    *program = QFile::encodeName(QCoreApplication::applicationFilePath());
    // Closing the window may mean going into the tray. MainWindow decides, and
    // says so itself when it is the end.
    QApplication::setQuitOnLastWindowClosed(false);

    QCoreApplication::setApplicationVersion(QStringLiteral(PIPECAST_VERSION));
    QCommandLineParser arguments;
    arguments.addHelpOption();
    arguments.addVersionOption();
    arguments.addOption({QString::fromLatin1(sp::Autostart::kTrayOption),
                         QStringLiteral("Start in the tray, without a window.")});
    QCommandLineOption updated(QString::fromLatin1(kUpdatedOption));
    updated.setFlags(QCommandLineOption::HiddenFromHelp); // that is between us and ourselves
    arguments.addOption(updated);
    arguments.process(app);
    const bool inTray = arguments.isSet(QString::fromLatin1(sp::Autostart::kTrayOption));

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

    const QString instanceSocket = runtimeDir + QStringLiteral("/pipecast.sock");

    if (!lock.tryLock(100)) {
        if (inTray) {
            return 0; // it is there already, and nobody has asked for a window
        }
        // The usual case: the window is in the tray, and this is someone who
        // wants it back.
        if (sp::SingleInstance::askToShow(instanceSocket)) {
            return 0;
        }

        // The copy that is running did not answer. Now it has to be explained.
        //
        // Say it in the terminal as well: a Pipecast started from a
        // console should explain the refusal where it is being read, not
        // only in a window.
        //
        // fputs specifically, not qWarning: under KDE qWarning output
        // goes to the system journal and never reaches the terminal —
        // checked, nothing there.
        std::fputs(qUtf8Printable(QCoreApplication::translate(
                       "main", "Pipecast is already running, a second copy is not needed.")),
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
                     QStringLiteral(PIPECAST_VERSION),
                     QCoreApplication::translate(
                         "main",
                         "Sounds into your microphone, and system audio on the air.\n"
                         "The virtual microphone runs as its own service and stays "
                         "in place when the program is closed."),
                     KAboutLicense::GPL_V3);
    KAboutData::setApplicationData(about);

    // Before the first window: a window shown in one look and repainted in
    // another is a flash in the face at every start.
    sp::Theme::set(settings.theme());
    sp::Theme::setAccent(QColor::fromString(settings.accent()));
    sp::Theme::setIconColour(QColor::fromString(settings.iconColour()));
    sp::Theme::apply(app);

    // Made here rather than complained about: the first thing a new user sees
    // must not be "the folder is not there" about a folder nobody has chosen.
    if (!settings.hasSoundFolder()) {
        QDir().mkpath(settings.soundFolder());
    }
    sp::SoundLibrary library;
    library.setRootPath(settings.soundFolder());

    sp::DecodeManager decoder(size_t(settings.memoryBudgetMb()) * 1024 * 1024);

    // One mirror of the audio graph for the whole application: the relay
    // and the microphone status both live off it. If it does not start, the
    // status says "PipeWire could not be queried" for as long as that is
    // true.
    sp::PipeWireGraph graph;
    graph.start();
    sp::VirtualMic virtualMic(&graph);

    // The microphone output is connected by MainWindow once the graph has
    // reported that the device is there — a few milliseconds from now.
    sp::AudioEngine engine;
    std::string engineError;
    const bool engineOk = engine.start(false, &engineError);

    sp::MainWindow window(&settings, &library, &engine, &decoder, &virtualMic, &graph);
    if (inTray) {
        window.startInTray();
    } else {
        window.show();
        if (arguments.isSet(updated)) {
            window.sayUpdated();
        }
    }
    sp::Autostart::repair();
    // An update has put the shipped icon back over the chosen one.
    sp::Icons::publishSoon();

    sp::SingleInstance instance;
    QObject::connect(&instance, &sp::SingleInstance::showRequested,
                     &window, &sp::MainWindow::reveal);
    instance.listen(instanceSocket);

    if (!engineOk && !inTray) { // in the tray its own notice will say so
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
    // graph and reports changes on its own. VirtualMic works the status out
    // from its signal, and does it more precisely: not four seconds
    // after the breakage, but at the same instant.

    // Hotkeys are registered after the window is shown: the portal may
    // want to show a confirmation dialog, and it needs a live interface.

    const int result = app.exec();

    // Teardown order matters: silence the audio first, release the data after.
    engine.stop();
    library.save();

    return result;
}

} // namespace

int main(int argc, char **argv)
{
    giveMemoryBack();
    QByteArray program;
    const int result = run(argc, argv, &program);
    if (result != sp::MainWindow::kRestart) {
        return result;
    }
    // There is another version in our place by now, and it becomes this very
    // process: to the desktop it is still the program it has started. Everything
    // that had to be let go of first has been, the lock of the only copy above all.
    QByteArray updated = QByteArray("--") + kUpdatedOption;
    char *const again[] = {program.data(), updated.data(), nullptr};
    ::execv(program.constData(), again);
    std::perror("pipecast");
    return 1;
}
