// The files, the settings and everything else that needs no window.
//
// Most tests here are defects that really were in the program.

#include "support.h"

#include "audio/LoudnessMeter.h"
#include "audio/WaveCache.h"
#include "core/Search.h"
#include "core/SingleInstance.h"
#include "input/KeyNames.h"
#include "net/SoundCatalog.h"
#include "net/UpdateChecker.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>

using namespace sp;

class Library : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() { QStandardPaths::setTestModeEnabled(!haveSound()); }

    /// Only what was there at the last scan used to survive.
    void categoryRenameKeepsFreshCuePoints()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkdir("Memes");
        writeWav(dir.filePath("Memes/one.wav"), 300);
        SoundLibrary library;
        library.setRootPath(dir.path());
        library.find(dir.filePath("Memes/one.wav"))->addCuePoint({QStringLiteral("drop"), 100});
        QVERIFY(library.renameCategory(QStringLiteral("Memes"), QStringLiteral("Jokes")));
        Sound *moved = library.find(dir.filePath("Jokes/one.wav"));
        QVERIFY(moved);
        QCOMPARE(moved->cuePoints().size(), 1);
    }

    /// The start is remembered as a number in the list of marks, and a new
    /// mark placed before it quietly took its number.
    void newMarkDoesNotMoveTheStart()
    {
        Sound sound;
        sound.addCuePoint({QStringLiteral("chorus"), 5000});
        sound.setDefaultCue(0);
        sound.addCuePoint({QStringLiteral("intro"), 1000});
        QCOMPARE(sound.startPositionMs(), 5000);
        sound.moveCuePoint(1, 200); // dragged past the other one
        sound.sortCuePoints();
        QCOMPARE(sound.startPositionMs(), 200);
        QCOMPARE(sound.cuePoints().first().name, QStringLiteral("chorus"));
    }

    void rootFolderCanStandAnywhere()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkdir("Memes");
        QDir(dir.path()).mkdir("Music");
        SoundLibrary library;
        library.setRootPath(dir.path());
        const QString root = SoundLibrary::rootCategoryLabel();
        QCOMPARE(library.categories(), (QStringList{root, "Memes", "Music"}));
        // Saved by a version in which the main folder could not be moved.
        library.setCategoryOrder({"Music", "Memes"});
        QCOMPARE(library.categories(), (QStringList{root, "Music", "Memes"}));
        library.setCategoryOrder({"Music", SoundLibrary::rootToken(), "Memes"});
        QCOMPARE(library.categories(), (QStringList{"Music", root, "Memes"}));
        // One that appears later is not hidden behind an order made without it.
        QDir(dir.path()).mkdir("New");
        library.rescan();
        QCOMPARE(library.categories(), (QStringList{"Music", root, "Memes", "New"}));
    }

    void deletedSoundComesBackAsItWas()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("one.wav");
        writeWav(path, 300);
        SoundLibrary library;
        library.setRootPath(dir.path());
        library.find(path)->setGain(0.25f);
        library.find(path)->addCuePoint({QStringLiteral("drop"), 100});

        const QString trashed = library.moveToTrash(library.indexOfPath(path));
        if (trashed.isEmpty() && !haveSound()) {
            QSKIP("there is no trash here; tests/with-private-pipewire.sh makes one");
        }
        QVERIFY(!trashed.isEmpty());
        QVERIFY(!QFile::exists(path));
        QVERIFY(!library.find(path));
        QVERIFY(library.putBack(trashed, path));
        QVERIFY(QFile::exists(path));
        QCOMPARE(library.find(path)->gain(), 0.25f);
        QCOMPARE(library.find(path)->cuePoints().size(), 1);
    }

    /// A new sound is brought to the volume of the others, but a folder full of
    /// sounds that has just been opened is not full of new sounds.
    void onlyAdditionsAreNewcomers()
    {
        QTemporaryDir dir;
        writeWav(dir.filePath("a.wav"), 50);
        writeWav(dir.filePath("b.wav"), 50);
        {
            SoundLibrary library;
            library.setRootPath(dir.path());
            QVERIFY(library.takeNewcomers().isEmpty());
        }
        writeWav(dir.filePath("c.wav"), 50); // while the program is closed
        SoundLibrary library;
        library.setRootPath(dir.path());
        QCOMPARE(library.takeNewcomers(), QStringList{dir.filePath("c.wav")});
        writeWav(dir.filePath("d.wav"), 50); // and while it is running
        library.rescan();
        QCOMPARE(library.takeNewcomers(), QStringList{dir.filePath("d.wav")});
    }

    /// What is played stays whole when it has to make room.
    void oldRecordingsMakeRoom()
    {
        QTemporaryDir dir;
        std::vector<std::string> files;
        for (int i = 0; i < 4; ++i) {
            files.push_back(dir.filePath(QStringLiteral("%1.wav").arg(i)).toStdString());
            writeWav(QString::fromStdString(files.back()), 2000);
        }
        DecodeManager decoder(1u << 20); // room for two and a half of them
        const AudioDataPtr first = decoder.acquire(files[0]);
        for (const std::string &file : files) {
            const AudioDataPtr data = decoder.acquire(file);
            QTRY_VERIFY(data->isComplete());
            QVERIFY(!data->isFailed());
        }
        QVERIFY(decoder.acquire(files[3]));
        QVERIFY2(decoder.usedBytes() < (2u << 20), qPrintable(QString::number(decoder.usedBytes())));
        QCOMPARE(first->durationMs(), 2000);
        QVERIFY(decoder.acquire(files[0]) != first); // it was thrown out, and is made anew
        QVERIFY(first->isComplete());
    }

    void oneKeyDoesOneThing()
    {
        Settings settings;
        settings.setHotkeyBindings({{"stop-all", "82"}, {"sound:/a", "79"}});
        QCOMPARE(settings.bindKey("sound:/b", "79"), QStringLiteral("sound:/a"));
        QCOMPARE(settings.hotkeyBindings(),
                 (QHash<QString, QString>{{"stop-all", "82"}, {"sound:/b", "79"}}));
        QVERIFY(settings.bindKey("sound:/b", {}).isEmpty());
        QCOMPARE(settings.hotkeyBindings().size(), 1);
    }

    /// Every write waits for the disk, and the window with it. A slider used to
    /// make a hundred of them.
    void settingsAreWrittenOnceTheHandStops()
    {
        const QString file = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                           + QStringLiteral("/pipecastrc");
        const auto onDisk = [&file] {
            return KConfigGroup(KSharedConfig::openConfig(file, KConfig::SimpleConfig,
                                                          QStandardPaths::AppDataLocation), "General")
                .readEntry("MicVolume", -1.0);
        };
        QTest::qWait(400); // whatever the tests before this one have left
        QFile::remove(file);
        {
            Settings settings;
            for (int i = 1; i <= 50; ++i) {
                settings.setMicVolume(float(i) / 100);
            }
            QVERIFY(!QFile::exists(file));
            QCOMPARE(settings.micVolume(), 0.5f); // while the program knows it at once
            QTRY_VERIFY(QFile::exists(file));
            settings.setMicVolume(0.75f);
        }
        QCOMPARE(onDisk(), 0.75); // the end of the program does not lose the last change
    }

    void searchUnderstandsTheOtherLayout_data()
    {
        QTest::addColumn<QString>("name");
        QTest::addColumn<QString>("query");
        QTest::addColumn<bool>("found");
        QTest::newRow("as typed")       << "Vine boom" << "vine" << true;
        QTest::newRow("latin as cyrillic") << "Vine boom" << QStringLiteral("мшту") << true;
        QTest::newRow("cyrillic as latin") << QStringLiteral("Тарзан") << "nfhp" << true;
        QTest::newRow("the letter yo")  << QStringLiteral("Орёт") << QStringLiteral("орет") << true;
        QTest::newRow("case")           << QStringLiteral("ТАРЗАН") << QStringLiteral("тар") << true;
        QTest::newRow("something else") << "Vine boom" << "siren" << false;
        QTest::newRow("nothing typed")  << "Vine boom" << "  " << true;
    }
    void searchUnderstandsTheOtherLayout()
    {
        QFETCH(QString, name);
        QFETCH(QString, query);
        QFETCH(bool, found);
        QCOMPARE(nameMatches(name, query), found);
    }

    // --- how loud and how it looks -----------------------------------------

    /// A tone of 997 Hz in both channels is as loud as its level says: that is
    /// how the standard is calibrated.
    void loudnessFollowsTheStandard_data()
    {
        QTest::addColumn<double>("amplitude");
        QTest::addColumn<int>("ms");
        QTest::addColumn<double>("expected");
        QTest::newRow("-20 dB, 3 s")            << 0.1 << 3000 << -20.0;
        QTest::newRow("-6 dB, 3 s")             << 0.5 << 3000 << -6.02;
        QTest::newRow("shorter than a block")   << 0.1 << 200  << -20.0;
    }
    void loudnessFollowsTheStandard()
    {
        QFETCH(double, amplitude);
        QFETCH(int, ms);
        QFETCH(double, expected);
        std::vector<int16_t> samples;
        for (int i = 0; i < kSampleRate / 1000 * ms; ++i) {
            const auto s = int16_t(amplitude * 32767 * std::sin(2 * M_PI * 997 * i / kSampleRate));
            samples.push_back(s);
            samples.push_back(s);
        }
        LoudnessMeter meter;
        meter.add(samples.data(), int(samples.size() / 2));
        QVERIFY2(std::abs(meter.lufs() - expected) < 0.3, qPrintable(QString::number(meter.lufs())));
    }

    void silenceDoesNotMakeASoundQuieter()
    {
        std::vector<int16_t> samples;
        for (int i = 0; i < kSampleRate * 6; ++i) {
            const auto s = i < kSampleRate * 2
                ? int16_t(3277 * std::sin(2 * M_PI * 997 * i / kSampleRate)) : int16_t(0);
            samples.push_back(s);
            samples.push_back(s);
        }
        LoudnessMeter meter;
        meter.add(samples.data(), int(samples.size() / 2));
        QVERIFY2(std::abs(meter.lufs() + 20) < 0.8, qPrintable(QString::number(meter.lufs())));
    }

    void portraitIsMadeOncePerFile()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("half.wav");
        // Loud, then nothing: the picture has to show exactly that.
        writeWav(path, 1000, [](double t) { return t < 0.5 ? 0.8 * std::sin(2 * M_PI * 440 * t) : 0.0; });

        WaveCache first;
        QSignalSpy made(&first, &WaveCache::ready);
        QVERIFY(!first.get(path));
        QTRY_COMPARE(made.size(), 1);
        const WaveThumbPtr wave = first.get(path);
        QVERIFY(wave);
        QCOMPARE(wave->durationMs, 1000);
        QVERIFY(wave->level[40] > 120);
        QVERIFY(wave->level[150] < 5);

        // Another start of the program reads it back without decoding.
        WaveCache second;
        const WaveThumbPtr again = second.get(path);
        QVERIFY(again);
        QCOMPARE(again->level, wave->level);

        // Another file under the same name is another sound.
        QTest::qWait(20);
        writeWav(path, 700);
        QSignalSpy remade(&second, &WaveCache::ready);
        QVERIFY(!second.get(path));
        QTRY_COMPARE(remade.size(), 1);
        QCOMPARE(second.get(path)->durationMs, 700);
    }

    // --- the catalog -------------------------------------------------------

    void pagesAreReadCarefully()
    {
        const QUrl from(QStringLiteral("https://www.example.org/en/search/?name=x"));
        const auto one = [&](const QString &inside) {
            return SoundCatalog::parse(QStringLiteral("<p><div class=\"instant\">%1</div><div class=\"instant\">"
                "<a href=\"/en/instant/z-1/\" class=\"instant-link\">Z</a><b onclick=\"play('/z.mp3')\"></b></div>")
                .arg(inside), from);
        };
        const QList<SoundCatalog::Entry> good = one(QStringLiteral(
            "<div style=\"background-color:#ABCDEF;\"></div><button onclick=\"play('/media/sounds/a&amp;b.mp3', 'l')\">"
            "</button><a href=\"/en/instant/a-b-7/\" class=\"instant-link x\">\n A &amp;lt; &quot;B&quot; &#1046;&#x27; </a>"));
        QCOMPARE(good.size(), 2);
        QCOMPARE(good.first().name, QStringLiteral("A &lt; \"B\" Ж'"));
        QCOMPARE(good.first().soundUrl, QStringLiteral("https://www.example.org/media/sounds/a&b.mp3"));
        QCOMPARE(good.first().color, QStringLiteral("ABCDEF"));
        QCOMPARE(good.first().slug, QStringLiteral("a-b-7"));
        // What cannot be played or named is left out, and does not take its
        // neighbour's sound or name.
        const QString link = QStringLiteral("<a href=\"/en/instant/q/\" class=\"instant-link\">Q</a>");
        for (const QString &bad : {link, QStringLiteral("<b onclick=\"play('/q.mp3')\"></b>"),
                 link + QStringLiteral("<b onclick=\"play('javascript:alert(1)')\"></b>"),
                 link + QStringLiteral("<b onclick=\"play('file:///etc/passwd')\"></b>"), QString()}) {
            const QList<SoundCatalog::Entry> rest = one(bad);
            QCOMPARE(rest.size(), 1);
            QCOMPARE(rest.first().name, QStringLiteral("Z"));
        }
        QVERIFY(SoundCatalog::parse(QStringLiteral("<html>something else</html>"), from).isEmpty());
    }

    void titlesBecomeUsableFileNames_data()
    {
        QTest::addColumn<QString>("title");
        QTest::addColumn<QString>("file");
        QTest::newRow("plain")   << "Vine boom" << "Vine boom.mp3";
        QTest::newRow("paths")   << "../../etc/passwd" << "_.._etc_passwd.mp3";
        QTest::newRow("hidden")  << ".bashrc" << "bashrc.mp3";
        QTest::newRow("control") << QStringLiteral("a\u0007b\nc") << "ab c.mp3";
        QTest::newRow("empty")   << "   " << "sound.mp3";
        QTest::newRow("cyrillic") << QStringLiteral("Кот: орёт?") << QStringLiteral("Кот_ орёт_.mp3");
    }
    void titlesBecomeUsableFileNames()
    {
        QFETCH(QString, title);
        QFETCH(QString, file);
        QCOMPARE(SoundCatalog::fileNameFor(title, QStringLiteral("https://x/y.mp3")), file);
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
};

QTEST_MAIN(Library)
#include "library.moc"
