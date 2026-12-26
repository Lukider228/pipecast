// The files, the settings and everything else that needs no window.
//
// Most tests here are defects that really were in the program.

#include "support.h"

#include "audio/LoudnessMeter.h"
#include "audio/Spectrum.h"
#include "audio/WaveCache.h"
#include "core/Search.h"
#include "core/SingleInstance.h"
#include "input/KeyNames.h"
#include "net/SoundCatalog.h"
#include "net/UpdateChecker.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QRegularExpression>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>

#include <map>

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

    static QString contentsOf(const char *file)
    {
        QFile f(QStringLiteral(PIPECAST_SOURCE "/") + QLatin1String(file));
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
    }

    /// One version, written in three places by hand.
    void versionIsTheSameEverywhere()
    {
        const QString version = QStringLiteral(PIPECAST_VERSION);
        const QString card = contentsOf("data/io.github.pipecast.metainfo.xml");
        const QRegularExpressionMatch newest =
            QRegularExpression(QStringLiteral("<release version=\"([^\"]+)\"")).match(card);
        QCOMPARE(newest.captured(1), version);
        QVERIFY(contentsOf("packaging/aur/pipecast/PKGBUILD").contains(QStringLiteral("\npkgver=%1\n").arg(version)));
        QVERIFY(contentsOf("packaging/aur/pipecast/.SRCINFO").contains(QStringLiteral("pkgver = %1\n").arg(version)));
    }

    /// Everything is translated, and the user is addressed as one addresses
    /// somebody one does not know.
    void russianIsCompleteAndPolite()
    {
        const QString text = contentsOf("translations/pipecast_ru.ts");
        QVERIFY(text.size() > 10000);
        QVERIFY(!text.contains(QStringLiteral("type=\"unfinished\"")));
        static const QRegularExpression familiar(QStringLiteral(
            "(?<![а-яё])(ты|тебя|тебе|тобой|твой|твоя|твоё|твои|твоего|твоей|твоим|твоём|твою|нажми|выбери|введи|"
            "включи|проверь|укажи|поставь|скачай|брось|напиши|потяни|найди|попробуй|слышишь|печатай)(?![а-яё])"),
            QRegularExpression::CaseInsensitiveOption | QRegularExpression::UseUnicodePropertiesOption);
        static const QRegularExpression translation(QStringLiteral("<translation>(.*?)</translation>"),
                                                    QRegularExpression::DotMatchesEverythingOption);
        for (auto it = translation.globalMatch(text); it.hasNext();) {
            const QString words = it.next().captured(1);
            QVERIFY2(!familiar.match(words).hasMatch(), qPrintable(words));
        }
        // No long dashes in what the program says, in either language.
        static const QRegularExpression said(QStringLiteral("<(?:source|translation)>([^<]*[—–][^<]*)<"));
        const QRegularExpressionMatch dash = said.match(text);
        QVERIFY2(!dash.hasMatch(), qPrintable(dash.captured(1)));
    }

    /// A tone lights the column of its own pitch, twice as quiet is lower, and
    /// silence is dark.
    void spectrumKnowsPitchFromPitch()
    {
        Spectrum spectrum(64);
        std::vector<float> sound(Spectrum::kFrames, 0.0f);
        for (const float level : spectrum.of(sound.data())) {
            QCOMPARE(level, 0.0f);
        }
        float before = 0;
        for (const double pitch : {60.0, 110.0, 440.0, 1000.0, 5200.0, 12000.0}) {
            for (const double loud : {0.5, 0.05}) {
                for (size_t i = 0; i < sound.size(); ++i) {
                    sound[i] = float(loud * std::sin(2 * M_PI * pitch * double(i) / kSampleRate));
                }
                const std::vector<float> &levels = spectrum.of(sound.data());
                const auto top = std::max_element(levels.begin(), levels.end());
                const double shown = spectrum.pitchOf(int(top - levels.begin()));
                QVERIFY2(shown > pitch / 1.2 && shown < pitch * 1.2, qPrintable(QStringLiteral("%1 for %2").arg(shown).arg(pitch)));
                QVERIFY(loud > 0.1 || *top < before);
                before = *top;
            }
        }
        QVERIFY(spectrum.pitchOf(0) < 60 && spectrum.pitchOf(63) > 10000);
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

    /// Kept is what somebody holds, and of the rest as much as there is room for:
    /// the long ones go first, those with keys last.
    void unusedRecordingsMakeRoom()
    {
        QTemporaryDir dir;
        const auto make = [&dir](const char *name, int ms) {
            const QString path = dir.filePath(QLatin1String(name));
            writeWav(path, ms);
            return path.toStdString();
        };
        const std::string songs[] = {make("song 0.wav", 5000), make("song 1.wav", 5000), make("song 2.wav", 5000)};
        const std::string keyed = make("keyed.wav", 300);
        const std::string shorts[] = {make("0.wav", 300), make("1.wav", 300), make("2.wav", 300)};

        DecodeManager decoder(3u << 20); // two songs and a little more
        std::map<std::string, std::weak_ptr<AudioData>> seen;
        const auto hear = [&](const std::string &file) {
            const AudioDataPtr data = decoder.acquire(file);
            seen[file] = data;
            QTRY_VERIFY(data->isComplete());
            QVERIFY(!data->isFailed());
        };
        const auto isKept = [&seen](const std::string &file) { return !seen[file].expired(); };

        decoder.preload(keyed);
        hear(keyed);
        for (const std::string &file : shorts) {
            hear(file);
        }
        // Held: played, or shown in the timeline. It is not reckoned with, and it
        // is not decoded again beside itself.
        AudioDataPtr held = decoder.acquire(songs[0]);
        QTRY_VERIFY(held->isComplete());
        seen[songs[0]] = held;
        hear(songs[1]);
        decoder.trim();
        hear(songs[2]);
        decoder.trim();
        QTRY_VERIFY(!isKept(songs[1])); // the one longest untouched of the long ones
        QCOMPARE(decoder.acquire(songs[0]), held);
        for (const std::string &file : shorts) {
            QVERIFY(isKept(file));
        }
        // Let go of, it is one of many.
        held.reset();
        hear(songs[2]);
        decoder.trim();
        QTRY_VERIFY(!isKept(songs[0]));
        QVERIFY(isKept(songs[2]));

        decoder.setBudget(600u << 10); // for one short one
        QTRY_VERIFY(!isKept(shorts[0]) && !isKept(shorts[2]) && !isKept(songs[2]));
        QVERIFY(isKept(keyed));
    }

    /// Going through a list of mixes used to decode every one of them to its end,
    /// 700 MB each, for nobody.
    void passedByIsNotDecoded()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("mix.wav");
        writeWav(path, 60000);
        DecodeManager decoder;
        const std::weak_ptr<AudioData> passed = decoder.acquire(path.toStdString());
        decoder.trim();
        QCOMPARE(decoder.usedBytes(), 0u);
        QTRY_VERIFY(passed.expired());

        // One with a key is wanted though nobody holds it yet.
        decoder.preload(path.toStdString());
        decoder.trim();
        const AudioDataPtr wanted = decoder.acquire(path.toStdString());
        QTRY_VERIFY(wanted->isComplete());
        QCOMPARE(wanted->durationMs(), 60000);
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

    void versionsAreComparedAsNumbers()
    {
        QVERIFY(UpdateChecker::isNewer(QStringLiteral("1.10.0"), QStringLiteral("1.9.3")));
        QVERIFY(!UpdateChecker::isNewer(QStringLiteral("1.9.3"), QStringLiteral("1.10.0")));
        QVERIFY(!UpdateChecker::isNewer(QStringLiteral("1.0.0"), QStringLiteral("1.0.0")));
    }

    void updateCheckUnderstandsTheAnswer_data()
    {
        QTest::addColumn<QByteArray>("answer");
        QTest::addColumn<QString>("expected");
        auto json = [](const char *tag) {
            return QByteArray("200 OK|{\"tag_name\":\"") + tag + "\"}";
        };
        QTest::newRow("newer")        << json("v99.0.0") << "available 99.0.0";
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
