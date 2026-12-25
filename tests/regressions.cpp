// Every test here is a defect that really was in the program.
//
// Run through tests/with-private-pipewire.sh (ctest does). Without it the
// tests that need sound are skipped: they must not play into the real
// microphone.

#include "audio/AudioEngine.h"
#include "audio/DecodeManager.h"
#include "audio/PipeWireGraph.h"
#include "audio/VirtualMic.h"
#include "core/Settings.h"
#include "core/SingleInstance.h"
#include "core/SoundLibrary.h"
#include "input/KeyNames.h"
#include "net/UpdateChecker.h"
#include "ui/CategoryBar.h"
#include "ui/MainWindow.h"
#include "ui/SoundGrid.h"
#include "ui/SoundTile.h"
#include "ui/WaveformWidget.h"

#include <QInputDialog>
#include <QMouseEvent>
#include <QStandardPaths>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolButton>

#include <memory>

using namespace sp;

namespace {

void writeWav(const QString &path, int ms)
{
    const int frames = kSampleRate / 1000 * ms;
    const quint32 bytes = quint32(frames) * 4;
    QByteArray out;
    auto u32 = [&out](quint32 v) { out.append(reinterpret_cast<char *>(&v), 4); };
    auto u16 = [&out](quint16 v) { out.append(reinterpret_cast<char *>(&v), 2); };
    out += "RIFF"; u32(36 + bytes); out += "WAVEfmt ";
    u32(16); u16(1); u16(2); u32(kSampleRate); u32(kSampleRate * 4); u16(4); u16(16);
    out += "data"; u32(bytes);
    for (int i = 0; i < frames; ++i) {
        const quint16 s = (i / 50 % 2) ? 6000 : 0;
        u16(s); u16(s);
    }
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(out);
}

/// Answer the next text dialog with this text.
void answerDialog(const QString &text)
{
    QTimer::singleShot(100, qApp, [text] {
        auto *dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
        QVERIFY(dialog);
        dialog->setTextValue(text);
        dialog->accept();
    });
}

/// The whole program without main(): a window over a temporary folder.
struct App {
    QTemporaryDir   dir;
    Settings        settings;
    SoundLibrary    library;
    DecodeManager   decoder{64u << 20};
    PipeWireGraph   graph;
    VirtualMic      mic{&graph};
    AudioEngine     engine;
    std::unique_ptr<MainWindow> window;

    explicit App(bool sound = false)
    {
        settings.setSingleSoundMode(false);
        settings.setHotkeyBindings({});
        settings.setLastCategory(SoundLibrary::rootCategoryLabel());
        QDir(dir.path()).mkdir(QStringLiteral("Memes"));
        writeWav(file("long.wav"), 3000);
        writeWav(file("short.wav"), 300);
        writeWav(file("Memes/one.wav"), 300);
        library.setRootPath(dir.path());
        if (sound) {
            graph.start();
            engine.start(false);
        }
        window = std::make_unique<MainWindow>(&settings, &library, &engine, &decoder,
                                              &mic, &graph);
        window->show();
        QCoreApplication::processEvents();
        if (sound) {
            engine.setMicOutputEnabled(true);
            QTest::qWait(300);
        }
    }
    ~App()
    {
        window.reset();
        engine.stop();
    }

    QString file(const char *name) const { return dir.filePath(QLatin1String(name)); }
    template <typename T> T *find() const { return window->findChild<T *>(); }

    bool ticking() const
    {
        for (QTimer *t : window->findChildren<QTimer *>(QString(), Qt::FindDirectChildrenOnly)) {
            if (t->isActive()) {
                return true;
            }
        }
        return false;
    }
    SoundTile *tile(const QString &path) const
    {
        for (SoundTile *t : window->findChildren<SoundTile *>()) {
            if (t->path() == path) {
                return t;
            }
        }
        return nullptr;
    }
    void waitDecoded(const QString &path)
    {
        const AudioDataPtr data = decoder.acquire(path.toStdString());
        QTRY_VERIFY(data->isComplete());
    }
};

bool haveSound() { return qEnvironmentVariableIsSet("PIPECAST_TEST_PIPEWIRE"); }

} // namespace

#define NEEDS_SOUND if (!haveSound()) QSKIP("needs tests/with-private-pipewire.sh")

class Regressions : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() { QStandardPaths::setTestModeEnabled(!haveSound()); }

    // --- files and settings ------------------------------------------------

    /// The waveform kept a pointer into a list that a rescan throws away.
    void waveformSurvivesNewFiles()
    {
        App app;
        app.waitDecoded(app.file("short.wav"));
        Q_EMIT app.find<SoundGrid>()->selectionChanged(app.file("short.wav"));
        for (int i = 0; i < 60; ++i) {
            writeWav(app.dir.filePath(QStringLiteral("a%1.wav").arg(i)), 10);
        }
        app.library.rescan();
        auto *wave = app.find<WaveformWidget>();
        QPixmap picture(wave->size());
        wave->render(&picture);
        QVERIFY(wave->isVisible());
    }

    void waveformGoesAwayWithItsFile()
    {
        App app;
        Q_EMIT app.find<SoundGrid>()->selectionChanged(app.file("short.wav"));
        QVERIFY(app.find<WaveformWidget>()->isVisible());
        QFile::remove(app.file("short.wav"));
        app.library.rescan();
        QVERIFY(!app.find<WaveformWidget>()->isVisible());
    }

    /// Only what was there at the last scan used to survive.
    void categoryRenameKeepsFreshCuePoints()
    {
        App app;
        app.library.find(app.file("Memes/one.wav"))->addCuePoint({QStringLiteral("drop"), 100});
        QVERIFY(app.library.renameCategory(QStringLiteral("Memes"), QStringLiteral("Jokes")));
        Sound *moved = app.library.find(app.file("Jokes/one.wav"));
        QVERIFY(moved);
        QCOMPARE(moved->cuePoints().size(), 1);
    }

    /// Of the three ways to move a file, only renaming the sound did this.
    void keyFollowsTheFile_data()
    {
        QTest::addColumn<QString>("how");
        QTest::addColumn<QString>("where");
        QTest::newRow("sound renamed")    << "rename"   << "Memes/two.wav";
        QTest::newRow("moved to a category") << "move"  << "one.wav";
        QTest::newRow("category renamed") << "category" << "Jokes/one.wav";
    }
    void keyFollowsTheFile()
    {
        QFETCH(QString, how);
        QFETCH(QString, where);
        App app;
        const QString prefix = QLatin1String(kSoundActionPrefix);
        app.settings.setHotkeyBindings({{prefix + app.file("Memes/one.wav"), "77"}});
        const int index = app.library.indexOfPath(app.file("Memes/one.wav"));
        if (how == "rename") {
            QVERIFY(app.library.renameSound(index, "two"));
        } else if (how == "move") {
            QVERIFY(app.library.moveToCategory(index, QString()));
        } else {
            QVERIFY(app.library.renameCategory("Memes", "Jokes"));
        }
        const QHash<QString, QString> expected{{prefix + app.dir.filePath(where), "77"}};
        QCOMPARE(app.settings.hotkeyBindings(), expected);
    }

    void renamedCategoryStaysOpen()
    {
        App app;
        auto *bar = app.find<CategoryBar>();
        bar->setCurrentCategory(QStringLiteral("Memes"));
        answerDialog(QStringLiteral("Jokes"));
        Q_EMIT bar->renameRequested(QStringLiteral("Memes"));
        QCOMPARE(bar->currentCategory(), QStringLiteral("Jokes"));
        QVERIFY(app.tile(app.file("Jokes/one.wav")));
    }

    // --- the tiles ---------------------------------------------------------

    void tileCanBeDraggedOntoATab()
    {
        App app;
        app.find<SoundGrid>()->setEditMode(true);
        SoundTile *tile = app.tile(app.file("short.wav"));
        QVERIFY(tile);

        QToolButton *tab = nullptr;
        for (auto *b : app.find<CategoryBar>()->findChildren<QToolButton *>()) {
            if (b->text().startsWith(QLatin1String("Memes"))) {
                tab = b;
            }
        }
        QVERIFY(tab);

        const QPoint from = tile->rect().center();
        const QPoint to = tab->mapToGlobal(tab->rect().center());
        auto send = [&](QEvent::Type type, const QPoint &global, Qt::MouseButtons held) {
            QMouseEvent event(type, tile->mapFromGlobal(QPointF(global)), QPointF(global),
                              Qt::LeftButton, held, Qt::NoModifier);
            QApplication::sendEvent(tile, &event);
        };
        send(QEvent::MouseButtonPress, tile->mapToGlobal(from), Qt::LeftButton);
        send(QEvent::MouseMove, tile->mapToGlobal(from) + QPoint(0, -30), Qt::LeftButton);
        send(QEvent::MouseMove, to, Qt::LeftButton);
        send(QEvent::MouseButtonRelease, to, Qt::NoButton);

        QVERIFY(QFile::exists(app.file("Memes/short.wav")));
        QVERIFY(!QFile::exists(app.file("short.wav")));
    }

    void pictureCanBeRemoved()
    {
        App app;
        app.library.find(app.file("short.wav"))->setImagePath(QStringLiteral("/x.png"));
        app.library.save();
        app.library.rescan();
        QVERIFY(app.tile(app.file("short.wav"))->hasImage());
        Q_EMIT app.find<SoundGrid>()->imageRemoveRequested(app.file("short.wav"));
        QVERIFY(!app.tile(app.file("short.wav"))->hasImage());
        QVERIFY(app.library.find(app.file("short.wav"))->imagePath().isEmpty());
    }

    // --- starting twice, and updates ---------------------------------------

    void secondStartAsksForTheWindow()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("s"));
        QVERIFY(!SingleInstance::askToShow(path));

        SingleInstance first;
        QSignalSpy asked(&first, &SingleInstance::showRequested);
        first.listen(path);
        bool answered = false;
        std::unique_ptr<QThread> second(QThread::create([&] {
            answered = SingleInstance::askToShow(path);
        }));
        second->start();
        QTRY_VERIFY(second->isFinished());
        QVERIFY(answered);
        QCOMPARE(asked.size(), 1);
    }

    void updateCheckUnderstandsTheAnswer_data()
    {
        QTest::addColumn<QByteArray>("answer");
        QTest::addColumn<QString>("expected");
        auto json = [](const char *tag) {
            return QByteArray("200 OK|{\"tag_name\":\"") + tag + "\"}";
        };
        QTest::newRow("newer")        << json("v99.0.0") << "available 99.0.0";
        QTest::newRow("not by letters") << json("v0.10.0") << "available 0.10.0";
        QTest::newRow("same") << json(PIPECAST_VERSION) << "latest";
        QTest::newRow("older")        << json("v0.0.1") << "latest";
        QTest::newRow("no releases")  << QByteArray("404 Not Found|{}") << "none";
        QTest::newRow("server error") << QByteArray("500 Oops|{}") << "failed";
        QTest::newRow("nonsense")     << QByteArray("200 OK|<html>") << "failed";
    }
    void updateCheckUnderstandsTheAnswer()
    {
        QFETCH(QByteArray, answer);
        QFETCH(QString, expected);
        QTcpServer server;
        QVERIFY(server.listen(QHostAddress::LocalHost));
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            QTcpSocket *socket = server.nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, socket, [socket, answer] {
                const QByteArray body = answer.mid(answer.indexOf('|') + 1);
                socket->write("HTTP/1.1 " + answer.left(answer.indexOf('|'))
                              + "\r\nConnection: close\r\nContent-Length: "
                              + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
        });

        UpdateChecker checker;
        checker.setEndpoint(QUrl(QStringLiteral("http://127.0.0.1:%1/").arg(server.serverPort())));
        QString got;
        connect(&checker, &UpdateChecker::updateAvailable, this,
                [&](const QString &v) { got = QStringLiteral("available ") + v; });
        connect(&checker, &UpdateChecker::upToDate, this, [&] { got = QStringLiteral("latest"); });
        connect(&checker, &UpdateChecker::noReleases, this, [&] { got = QStringLiteral("none"); });
        connect(&checker, &UpdateChecker::failed, this, [&] { got = QStringLiteral("failed"); });
        checker.check();
        QTRY_VERIFY(!got.isEmpty());
        QCOMPARE(got, expected);
    }

    // --- playback ----------------------------------------------------------

    /// What the tray is for.
    void keysWorkWithTheWindowClosed()
    {
        NEEDS_SOUND;
        App app(true);
        app.window->hide();
        QMetaObject::invokeMethod(app.window.get(), "onShortcutActivated",
                                  Q_ARG(QString, kSoundActionPrefix + app.file("short.wav")));
        QTest::qWait(100);
        QVERIFY(app.engine.isPlaying());
        QTRY_VERIFY_WITH_TIMEOUT(!app.ticking(), 2500);
        QVERIFY(!app.window->isVisible());
    }

    /// "The latest one has ended" used to stop everything.
    void soundsEndOnTheirOwn()
    {
        NEEDS_SOUND;
        App app(true);
        auto *grid = app.find<SoundGrid>();
        Q_EMIT grid->activated(app.file("long.wav"));
        QTest::qWait(150);
        Q_EMIT grid->activated(app.file("short.wav"));
        QTest::qWait(1000);
        QVERIFY(app.engine.isPlaying());
        QTRY_VERIFY_WITH_TIMEOUT(!app.engine.isPlaying(), 4000);
        QTRY_VERIFY(!app.ticking());
    }

    void previewLetsTheProgramSleep()
    {
        NEEDS_SOUND;
        App app(true);
        Q_EMIT app.find<SoundGrid>()->previewRequested(app.file("short.wav"));
        QTest::qWait(150);
        QVERIFY(app.ticking());
        QTRY_VERIFY_WITH_TIMEOUT(!app.ticking(), 2500);
    }

    void unreadableFileIsReportedOnce()
    {
        NEEDS_SOUND;
        App app(true);
        QFile broken(app.file("broken.mp3"));
        QVERIFY(broken.open(QIODevice::WriteOnly));
        broken.write("not audio at all");
        broken.close();
        app.library.rescan();
        for (auto *b : app.window->findChildren<QToolButton *>()) {
            if (b->toolTip().startsWith(QLatin1String("Repeat"))) {
                b->setChecked(true);
            }
        }
        Q_EMIT app.find<SoundGrid>()->activated(app.file("broken.mp3"));
        QTRY_VERIFY_WITH_TIMEOUT(!app.ticking(), 2500);
    }

    /// Sounds pressed without a microphone went off at once when it came back.
    void nothingPilesUpWithoutAMicrophone()
    {
        NEEDS_SOUND;
        App app(true);
        app.engine.setMicOutputEnabled(false);
        const AudioDataPtr data = app.decoder.acquire(app.file("short.wav").toStdString());
        for (int i = 0; i < 5; ++i) {
            app.engine.play(data);
        }
        QTest::qWait(700);
        QVERIFY(!app.engine.isPlaying());
        app.engine.setMicOutputEnabled(true);
        QTest::qWait(150);
        QVERIFY(!app.engine.isPlaying());
    }

    /// A key can start a sound with the relay open.
    void relayPageStaysClean()
    {
        NEEDS_SOUND;
        App app(true);
        for (auto *b : app.window->findChildren<QToolButton *>()) {
            if (b->text() == QLatin1String("Relay")) {
                b->setChecked(true);
            }
        }
        QMetaObject::invokeMethod(app.window.get(), "onShortcutActivated",
                                  Q_ARG(QString, kSoundActionPrefix + app.file("short.wav")));
        QTest::qWait(100);
        QVERIFY(app.engine.isPlaying());
        QVERIFY(!app.find<WaveformWidget>()->isVisible());
    }

    /// The status comes from the graph; no process is started for it.
    void microphoneStatusFollowsTheGraph()
    {
        NEEDS_SOUND;
        PipeWireGraph graph;
        VirtualMic mic(&graph);
        QCOMPARE(mic.lastStatus(), VirtualMic::Status::NoPipeWire);
        QVERIFY(graph.start());
        QTRY_COMPARE(mic.lastStatus(), VirtualMic::Status::Missing);
    }
};

QTEST_MAIN(Regressions)
#include "regressions.moc"
