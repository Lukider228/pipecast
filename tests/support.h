#pragma once

// What the tests have in common: a folder of made-up sounds and the whole
// program over it, without main() and without anything of the real user.

#include "audio/AudioEngine.h"
#include "audio/DecodeManager.h"
#include "audio/PipeWireGraph.h"
#include "audio/VirtualMic.h"
#include "core/Settings.h"
#include "core/SoundLibrary.h"
#include "ui/MainWindow.h"
#include "ui/SoundGrid.h"
#include "ui/Theme.h"
#include "ui/Timeline.h"

#include <QApplication>
#include <QBuffer>
#include <QImage>
#include <QLocalServer>
#include <QLocalSocket>
#include <QMenu>
#include <QMouseEvent>
#include <QProcess>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QUrlQuery>

#include <cmath>
#include <functional>
#include <memory>

namespace sp {

/// A wave file whose sample at second t is shape(t), −1…1.
inline void writeWav(const QString &path, int ms, const std::function<double(double)> &shape = {},
                     int rate = kSampleRate)
{
    const int frames = rate / 1000 * ms;
    const quint32 bytes = quint32(frames) * 4;
    QByteArray out;
    const auto u32 = [&out](quint32 v) { out.append(reinterpret_cast<char *>(&v), 4); };
    const auto u16 = [&out](quint16 v) { out.append(reinterpret_cast<char *>(&v), 2); };
    out += "RIFF"; u32(36 + bytes); out += "WAVEfmt ";
    u32(16); u16(1); u16(2); u32(quint32(rate)); u32(quint32(rate) * 4); u16(4); u16(16);
    out += "data"; u32(bytes);
    for (int i = 0; i < frames; ++i) {
        const double v = shape ? shape(double(i) / rate) : (i / 50 % 2 ? 0.18 : 0.0);
        const auto s = quint16(qint16(std::clamp(v, -1.0, 1.0) * 32767));
        u16(s); u16(s);
    }
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(out);
}

inline QByteArray pngOf(const QImage &picture)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    picture.save(&buffer, "PNG");
    return bytes;
}

/// Put a picture into such a file, the way the programs that make music do.
inline void addCover(const QString &wav, const QImage &picture)
{
    const QByteArray png = pngOf(picture);
    const auto big = [](quint32 v) { return QByteArray::fromRawData("", 0) + char(v >> 24) + char(v >> 16) + char(v >> 8) + char(v); };
    const auto seven = [](quint32 v) { return QByteArray() + char(v >> 21 & 127) + char(v >> 14 & 127) + char(v >> 7 & 127) + char(v & 127); };
    const QByteArray body = QByteArray(1, 0) + "image/png" + QByteArray(1, 0) + char(3) + QByteArray(1, 0) + png;
    const QByteArray frame = "APIC" + big(quint32(body.size())) + QByteArray(2, 0) + body;
    QByteArray tag = "ID3" + QByteArray::fromHex("030000") + seven(quint32(frame.size())) + frame;
    tag.append(tag.size() % 2, char(0));
    const auto little = [](quint32 v) { return QByteArray(reinterpret_cast<const char *>(&v), 4); };
    QFile file(wav);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QByteArray all = file.readAll();
    file.close();
    all.insert(36, "id3 " + little(quint32(tag.size())) + tag); // before the sound itself
    all.replace(4, 4, little(quint32(all.size() - 8)));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(all);
}

inline std::function<double(double)> tone(double hertz, double amplitude)
{
    return [=](double t) { return amplitude * std::sin(2 * M_PI * hertz * t); };
}

/// Which real microphones there are, as far as `pactl` knows in the tests.
inline void putMicrophones(const QStringList &lines)
{
    QFile file(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/microphones"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(lines.join(QLatin1Char('\n')).toUtf8() + (lines.isEmpty() ? "" : "\n"));
}

/// The virtual microphone as the real services make it, in the PipeWire of the tests:
/// the device, the voice that goes into it, and somebody who listens.
struct FakeMicrophone {
    QProcess device;
    QProcess voice;
    QProcess listener;

    void plugIn()
    {
        device.start(QStringLiteral("pw-loopback"),
                     {QStringLiteral("--capture-props={ node.name = pipecast_vmic_in target.object = pipecast_mic_sink "
                                     "stream.capture.sink = true node.passive = true }"),
                      QStringLiteral("--playback-props={ node.name = pipecast_mic media.class = Audio/Source "
                                     "node.description = \"Pipecast Microphone\" audio.position = [ FL FR ] }")});
        QVERIFY(device.waitForStarted());
    }
    void speak(const QString &wav)
    {
        voice.start(QStringLiteral("pw-play"),
                    {QStringLiteral("--target"), QStringLiteral("pipecast_mic_sink"), QStringLiteral("-P"),
                     QStringLiteral("{ node.name = pipecast_passthru_out }"), wav});
        QVERIFY(voice.waitForStarted());
    }
    void listen(const QString &name)
    {
        listener.start(QStringLiteral("pw-record"),
                       {QStringLiteral("--target"), QStringLiteral("pipecast_mic"), QStringLiteral("-P"),
                        QStringLiteral("{ application.name = \"%1\" node.name = \"%1\" }").arg(name),
                        QStringLiteral("/dev/null")});
        QVERIFY(listener.waitForStarted());
    }
    static void end(QProcess &process)
    {
        process.terminate();
        if (!process.waitForFinished(2000)) {
            process.kill();
            process.waitForFinished(1000);
        }
    }
    ~FakeMicrophone()
    {
        for (QProcess *process : {&listener, &voice, &device}) {
            if (process->state() != QProcess::NotRunning) {
                end(*process);
            }
        }
    }
};

/// Stands in for pipecast-hotkeyd: speaks its protocol, reads no keyboard.
struct FakeKeyService {
    QLocalServer  server;
    QLocalSocket *client = nullptr;
    QStringList   heard;

    FakeKeyService()
    {
        const QString path = qEnvironmentVariable("PIPECAST_HOTKEYD_SOCKET");
        QLocalServer::removeServer(path);
        server.listen(path);
        QObject::connect(&server, &QLocalServer::newConnection, &server, [this] {
            client = server.nextPendingConnection();
            QObject::connect(client, &QLocalSocket::readyRead, &server, [this] {
                while (client->canReadLine()) {
                    heard << QString::fromUtf8(client->readLine()).trimmed();
                }
            });
            say("HELLO 2");
        });
    }
    void say(const char *line)
    {
        client->write(line);
        client->write("\n");
        client->flush();
    }
};

/// Stands in for the Myinstants site: its pages as they are, with sounds made
/// here. Three pages, 82 hits, and two of them are called "Bruh".
struct FakeSite {
    QTcpServer  server;
    int         status = 200;
    bool        newLayout = false; ///< they have redone their pages
    int         soundDelayMs = 0;
    QStringList asked;

    static constexpr int kHits = 82;

    FakeSite()
    {
        server.listen(QHostAddress::LocalHost);
        qputenv("PIPECAST_CATALOG_URL", address().toUtf8());
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            QTcpSocket *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, &server, [this, socket] {
                const QUrl url(address() + QString::fromUtf8(socket->readLine()).split(QLatin1Char(' ')).value(1));
                socket->readAll();
                asked << url.toString();
                if (soundDelayMs > 0 && url.path().startsWith(QLatin1String("/media/"))) {
                    QTimer::singleShot(soundDelayMs, socket, [this, socket, url] { answer(socket, url); });
                } else {
                    answer(socket, url);
                }
            });
            QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        });
    }
    // Nobody lives there: without an address the next test would go to the real one.
    ~FakeSite() { qputenv("PIPECAST_CATALOG_URL", "http://127.0.0.1:9"); }
    QString address() const { return QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()); }

    static QString nameOf(int hit)
    {
        static const char *names[] = {
            "Vine boom", "Metal pipe falling", "Windows XP startup", "Bruh", "Bruh",
            "Airhorn", "Rock &amp; roll", "Drum roll", "Dial-up modem", "Don&#x27;t"};
        return hit < 10 ? QString::fromLatin1(names[hit]) : QStringLiteral("Sound %1").arg(hit);
    }
    /// Every sound has a length of its own, to tell by it which one plays.
    static int lengthOf(int hit) { return 900 + hit * 100; }

private:
    void answer(QTcpSocket *socket, const QUrl &url)
    {
        QByteArray body;
        QByteArray type = "text/html; charset=utf-8";
        int code = status;
        if (url.path().startsWith(QLatin1String("/media/"))) {
            QTemporaryDir dir;
            writeWav(dir.filePath(QStringLiteral("x.wav")),
                     lengthOf(url.path().section(QLatin1Char('-'), -1).section(QLatin1Char('.'), 0, 0).toInt()),
                     {}, 8000);
            QFile file(dir.filePath(QStringLiteral("x.wav")));
            if (file.open(QIODevice::ReadOnly)) {
                body = file.readAll();
            }
            type = "audio/x-wav";
        } else if (code == 200) {
            const QUrlQuery query(url);
            const int page = std::max(1, query.queryItemValue(QStringLiteral("page")).toInt());
            const int from = (page - 1) * 36;
            if (from >= kHits || query.queryItemValue(QStringLiteral("name")) == QLatin1String("nothing")) {
                code = 404;
                body = "<html><body>No results</body></html>";
            } else {
                body = newLayout ? "<html><body><main>" : "<html><body><div id=\"instants_container\">";
                for (int hit = from; hit < std::min(from + 36, kHits); ++hit) {
                    const QString sound = QStringLiteral("/media/sounds/s-%1.wav").arg(hit);
                    body += (newLayout
                        ? QStringLiteral("<article data-sound=\"%1\">%2</article>\n").arg(sound, nameOf(hit))
                        : QStringLiteral(
                              "<div class=\"instant\">\n"
                              "<div class=\"circle small-button-background\" style=\"background-color:#%4;\"></div>\n"
                              "<button class=\"small-button\" onclick=\"play('%1', 'loader-%3', 's-%3')\" title=\"Play\" type=\"button\"></button>\n"
                              "<a href=\"/en/instant/s-%3/\" class=\"instant-link link-secondary\">%2</a>\n"
                              "<div class=\"result-page-instant-sharebox\"></div></div>\n")
                              .arg(sound, nameOf(hit)).arg(hit)
                              .arg(QStringList{"FF0000", "00FF00", "FFFFFF", "2255FF", "111111"}.at(hit % 5))).toUtf8();
                }
            }
        } else {
            body = "Not for programs";
        }
        socket->write("HTTP/1.1 " + QByteArray::number(code) + " X\r\nConnection: close\r\nContent-Type: "
                      + type + "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
        socket->disconnectFromHost();
    }
};

/// Stands in for Tenor: a page with its finds in a script, and their pictures.
struct FakePictures {
    QTcpServer  server;
    int         status = 200;
    bool        newLayout = false;
    int         hits = 50;
    QStringList asked;

    FakePictures()
    {
        server.listen(QHostAddress::LocalHost);
        qputenv("PIPECAST_PICTURE_SITE", address().toUtf8());
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            QTcpSocket *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, &server, [this, socket] {
                const QUrl url(address() + QString::fromUtf8(socket->readLine()).split(QLatin1Char(' ')).value(1));
                socket->readAll();
                asked << url.path();
                QByteArray type = "text/html; charset=utf-8";
                QByteArray body = "Not for programs";
                int code = status;
                if (url.path().startsWith(QLatin1String("/still/"))) {
                    QImage picture(320, 200, QImage::Format_RGB32);
                    picture.fill(colourOf(url.path().section(QLatin1Char('-'), -1).section(QLatin1Char('.'), 0, 0).toInt()));
                    body = pngOf(picture);
                    type = "image/png";
                    code = 200;
                } else if (code == 200) {
                    QStringList found;
                    for (int i = 0; i < (url.path().contains(QLatin1String("nothing")) ? 0 : hits); ++i) {
                        found << QStringLiteral("{\"id\":\"%1\",\"media_formats\":{\"gif\":{\"url\":\"%2/moving/%1.gif\"},"
                                                "\"gifpreview\":{\"url\":\"%2/still/p-%1.png\",\"dims\":[320,200]}},"
                                                "\"content_description\":\"picture %1\"}").arg(i).arg(address());
                    }
                    body = newLayout ? QByteArray("<html><body><main></main></body></html>")
                                     : "<html><head><script id=\"store-cache\" type=\"text/x-cache\" nonce=\"x\">{\"universal\":{\"search\":{\"q\":{\"results\":["
                                           + found.join(QLatin1Char(',')).toUtf8() + "]}}}}</script></head></html>";
                }
                socket->write("HTTP/1.1 " + QByteArray::number(code) + " X\r\nConnection: close\r\nContent-Type: " + type
                              + "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
            QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        });
    }
    ~FakePictures() { qputenv("PIPECAST_PICTURE_SITE", "http://127.0.0.1:9"); }
    QString address() const { return QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()); }
    static QColor colourOf(int hit) { return QColor::fromHsv(hit * 37 % 360, 200, 220); }
};

/// Stands in for GitHub: there is a version 99, and its source is a script and
/// nothing else.
struct FakeRelease {
    QTcpServer    server;
    QTemporaryDir dir;
    QByteArray    tag = "v99.0.0";
    int           status = 200;
    QByteArray    archive;
    QStringList   asked;

    /// What scripts/update.sh does in that version.
    explicit FakeRelease(const QByteArray &script)
    {
        add(QStringLiteral("scripts/update.sh"), script);
        // What install.sh leaves behind, for a copy that may be replaced.
        for (const char *path : {"home/bin", "home/share/pipecast/scripts"}) {
            QDir(dir.path()).mkpath(QLatin1String(path));
        }
        for (const char *path : {"home/bin/pipecast", "home/share/pipecast/scripts/install-virtual-mic.sh"}) {
            QFile file(dir.filePath(QLatin1String(path)));
            (void)file.open(QIODevice::WriteOnly);
        }

        server.listen(QHostAddress::LocalHost);
        qputenv("PIPECAST_UPDATE_SITE", QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()).toUtf8());
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            QTcpSocket *socket = server.nextPendingConnection();
            QObject::connect(socket, &QTcpSocket::readyRead, &server, [this, socket] {
                const QByteArray path = socket->readLine().split(' ').value(1);
                socket->readAll();
                asked << QString::fromLatin1(path);
                const QByteArray body = path == "/latest" ? "{\"tag_name\":\"" + tag + "\"}" : archive;
                socket->write("HTTP/1.1 " + QByteArray::number(path == "/latest" ? 200 : status)
                              + " X\r\nConnection: close\r\nContent-Length: " + QByteArray::number(body.size())
                              + "\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
        });
    }
    ~FakeRelease() { qputenv("PIPECAST_UPDATE_SITE", "http://127.0.0.1:9"); }

    /// Another file of that version.
    void add(const QString &path, const QByteArray &content)
    {
        put(dir.filePath(QStringLiteral("pipecast-99.0.0/") + path), content);
        QProcess tar;
        tar.start(QStringLiteral("tar"), {QStringLiteral("-czC"), dir.path(), QStringLiteral("pipecast-99.0.0")});
        tar.waitForFinished();
        archive = tar.readAllStandardOutput();
    }
    static void put(const QString &path, const QByteArray &content)
    {
        QDir().mkpath(QFileInfo(path).path());
        QFile file(path);
        if (file.open(QIODevice::WriteOnly)) {
            file.write(content);
            file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        }
    }
    QString home() const { return dir.filePath(QStringLiteral("home")); }
    QString program() const { return home() + QStringLiteral("/bin/pipecast"); }
};

/// The whole program over a temporary folder.
struct App {
    QTemporaryDir   dir;
    Settings        settings;
    SoundLibrary    library;
    DecodeManager   decoder{64u << 20};
    PipeWireGraph   graph;
    VirtualMic      mic{&graph};
    AudioEngine     engine;
    std::unique_ptr<MainWindow> window;

    explicit App(bool sound = false, const std::function<void(App &)> &prepare = {})
    {
        settings.setSingleSoundMode(false);
        settings.setHotkeyBindings({});
        settings.setCategoryOrder({});
        settings.setLevelNewSounds(false);
        settings.setSoundView(QStringLiteral("tiles"));
        settings.setLastCategory(SoundLibrary::rootCategoryLabel());
        settings.setWelcomed(true); // the first steps would cover everything
        if (prepare) {
            prepare(*this);
        } else {
            QDir(dir.path()).mkdir(QStringLiteral("Memes"));
            QDir(dir.path()).mkdir(QStringLiteral("Music"));
            writeWav(file("long.wav"), 3000);
            writeWav(file("short.wav"), 300);
            writeWav(file("Memes/one.wav"), 300);
        }
        Theme::apply(*qobject_cast<QApplication *>(QCoreApplication::instance()));
        library.setRootPath(dir.path());
        if (sound) {
            graph.start();
            engine.start(false);
        }
        window = std::make_unique<MainWindow>(&settings, &library, &engine, &decoder, &mic, &graph);
        window->resize(880, 700);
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
    Player *player() const { return window->player(); }
    SoundGrid *grid() const { return window->findChild<SoundGrid *>(); }
    Timeline *timeline() const { return window->findChild<Timeline *>(); }
    template <typename T> T *find() const { return window->findChild<T *>(); }

    SoundTile *tile(const QString &path) const { return grid()->tileFor(path); }

    /// A real press with the mouse, through the widget's own events.
    static void press(QWidget *widget, const QPoint &at, Qt::MouseButton button = Qt::LeftButton)
    {
        send(widget, QEvent::MouseButtonPress, at, button, button);
        send(widget, QEvent::MouseButtonRelease, at, button, Qt::NoButton);
    }
    static void doublePress(QWidget *widget, const QPoint &at)
    {
        press(widget, at);
        send(widget, QEvent::MouseButtonDblClick, at, Qt::LeftButton, Qt::LeftButton);
        send(widget, QEvent::MouseButtonRelease, at, Qt::LeftButton, Qt::NoButton);
    }
    static void send(QWidget *widget, QEvent::Type type, const QPoint &at, Qt::MouseButton button,
                     Qt::MouseButtons held)
    {
        QMouseEvent event(type, QPointF(at), QPointF(widget->mapToGlobal(at)), button, held,
                          Qt::NoModifier);
        QApplication::sendEvent(widget, &event);
    }
    /// Take something by one point and let go of it at another, given on the
    /// screen.
    static void drag(QWidget *widget, const QPoint &from, const QPoint &toGlobal)
    {
        send(widget, QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        const QPoint start = widget->mapToGlobal(from);
        for (int step = 1; step <= 6; ++step) {
            const QPoint at = start + (toGlobal - start) * step / 6;
            QMouseEvent event(QEvent::MouseMove, QPointF(widget->mapFromGlobal(at)), QPointF(at),
                              Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(widget, &event);
        }
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(widget->mapFromGlobal(toGlobal)),
                            QPointF(toGlobal), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(widget, &release);
    }
    /// Choose this item from the next menu that opens.
    static void chooseFromMenu(const QString &beginning)
    {
        QTimer::singleShot(60, qApp, [beginning] {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            QVERIFY(menu);
            for (QAction *action : menu->actions()) {
                if (action->text().startsWith(beginning)) {
                    action->trigger();
                    menu->close();
                    return;
                }
            }
            menu->close();
            QFAIL(qPrintable(QStringLiteral("no such item: ") + beginning));
        });
    }
};

inline bool haveSound() { return qEnvironmentVariableIsSet("PIPECAST_TEST_PIPEWIRE"); }

} // namespace sp

#define NEEDS_SOUND if (!sp::haveSound()) QSKIP("needs tests/with-private-pipewire.sh")
