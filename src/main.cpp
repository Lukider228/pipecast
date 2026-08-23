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
#include <QLockFile>
#include <QMessageBox>
#include <QStandardPaths>
#include <QTimer>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);

    // Только одна копия за раз.
    //
    // Две запущенные копии обе подключаются к микрофонному приёмнику и
    // обе создают шину трансляции: звуки задваиваются, а собеседник
    // слышит эхо. Разбираться в этом со стороны невозможно — выглядит
    // как поломка звука, а не как вторая копия.
    //
    // QLockFile переживает и падение: если процесс умер, не убрав файл,
    // блокировка снимается автоматически по мёртвому pid.
    const QString runtimeDir =
        QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    QDir().mkpath(runtimeDir);
    QLockFile lock(runtimeDir + QStringLiteral("/pipecast.lock"));
    lock.setStaleLockTime(0);

    if (!lock.tryLock(100)) {
        // В терминал — тоже: запущенный из консоли Pipecast должен
        // объяснять отказ там, где его читают, а не только окном.
        //
        // Именно fputs, а не qWarning: в KDE вывод qWarning уходит в
        // журнал системы и до терминала не доходит — проверено, пусто.
        std::fputs("Pipecast уже запущен — вторая копия не нужна.\n", stderr);
        QMessageBox::information(
            nullptr, QStringLiteral("Pipecast"),
            QCoreApplication::translate("main",
                "Pipecast уже запущен.\n\n"
                "Вторая копия работать не сможет: обе подключились бы к "
                "виртуальному микрофону, и собеседник слышал бы всё дважды."));
        return 0;
    }

    KLocalizedString::setApplicationDomain("pipecast");

    KAboutData about(QStringLiteral("pipecast"),
                     QStringLiteral("Pipecast"),
                     QStringLiteral("0.1.0"),
                     QStringLiteral("Звуки в микрофон и трансляция системного звука.\n"
                                    "Виртуальный микрофон живёт отдельным сервисом "
                                    "и не пропадает, когда программа закрыта."),
                     KAboutLicense::GPL_V3);
    KAboutData::setApplicationData(about);

    QApplication::setWindowIcon(QIcon::fromTheme(QStringLiteral("pipecast")));

    sp::Settings settings;

    // Схема выбирается до стилей: таблица собирается уже под её цвет.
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
        QMessageBox::critical(&window, QObject::tr("Звук недоступен"),
            QObject::tr("Не удалось запустить аудиодвижок:\n%1\n\n"
                        "Проверь, что PipeWire работает: systemctl --user status pipewire")
                .arg(QString::fromStdString(engineError)));
    }

    // Виртуальный микрофон могут поднять или уронить в любой момент —
    // перезапустили PipeWire, закрыли EasyEffects. Периодический опрос
    // стоит копейки и позволяет сказать об этом раньше, чем собеседник
    // спросит «тебя не слышно».
    QTimer micWatch;
    micWatch.setInterval(4000);
    QObject::connect(&micWatch, &QTimer::timeout, &virtualMic, [&virtualMic] {
        virtualMic.check();
    });
    micWatch.start();

    // Клавиши регистрируем после показа окна: портал может захотеть
    // показать диалог подтверждения, и ему нужен уже живой интерфейс.

    const int result = app.exec();

    // Порядок разрушения важен: сначала гасим звук, потом отпускаем данные.
    engine.stop();
    library.save();

    return result;
}
