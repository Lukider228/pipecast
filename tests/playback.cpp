// What is heard. Runs only through tests/with-private-pipewire.sh (ctest does
// that): none of it may reach the real microphone.

#include "support.h"

#include "audio/BroadcastRouter.h"
#include "audio/WaveCache.h"
#include "input/KeyNames.h"

#include <QProcess>

#include <algorithm>
#include <vector>

using namespace sp;

class Playback : public QObject {
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() { QStandardPaths::setTestModeEnabled(!haveSound()); }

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
        QTRY_VERIFY_WITH_TIMEOUT(!app.player()->isAwake(), 2500);
        QVERIFY(!app.window->isVisible());
    }

    /// "The latest one has ended" used to stop everything.
    void soundsEndOnTheirOwn()
    {
        NEEDS_SOUND;
        App app(true);
        app.player()->play(app.file("long.wav"));
        QTest::qWait(150);
        app.player()->play(app.file("short.wav"));
        QTest::qWait(1000);
        QVERIFY(app.engine.isPlaying());
        QCOMPARE(app.player()->voices().size(), 1);
        QTRY_VERIFY_WITH_TIMEOUT(!app.engine.isPlaying(), 4000);
        QTRY_VERIFY(!app.player()->isAwake());
    }

    void previewLetsTheProgramSleep()
    {
        NEEDS_SOUND;
        App app(true);
        app.player()->playPrivately(app.file("short.wav"));
        QTest::qWait(150);
        QVERIFY(app.player()->isAwake());
        QTRY_VERIFY_WITH_TIMEOUT(!app.player()->isAwake(), 2500);
    }

    void pauseLetsTheProgramSleep()
    {
        NEEDS_SOUND;
        App app(true);
        const QString path = app.file("long.wav");
        app.player()->play(path);
        QTest::qWait(300);
        app.player()->setPaused(path, true);
        QTRY_VERIFY(!app.player()->isAwake());
        const qint64 held = app.player()->find(path)->positionMs;
        QTest::qWait(200);
        QVERIFY(app.player()->find(path));
        app.player()->setPaused(path, false);
        QTest::qWait(300);
        QVERIFY(app.player()->find(path)->positionMs > held + 100);
    }

    void repeatRepeatsUntilSwitchedOff()
    {
        NEEDS_SOUND;
        App app(true);
        const QString path = app.file("short.wav");
        app.player()->setLoop(true);
        app.player()->play(path);
        const quint64 first = app.player()->latest()->id;
        // Meanwhile another one is looked at and listened to, with one sound
        // at a time asked for. The next round must leave both alone.
        app.settings.setSingleSoundMode(true);
        app.player()->playPrivately(app.file("long.wav"));
        QCOMPARE(app.player()->voices().size(), 2);
        QCOMPARE(app.grid()->selectedPath(), app.file("long.wav"));
        QTRY_VERIFY(app.player()->find(path) && app.player()->find(path)->id != first);
        QCOMPARE(app.player()->voices().size(), 2);
        QCOMPARE(app.grid()->selectedPath(), app.file("long.wav"));
        app.player()->stop(Player::Kind::Private);
        QVERIFY(app.player()->isPlaying());
        app.player()->setLoop(false);
        QTRY_VERIFY_WITH_TIMEOUT(!app.player()->isPlaying(), 2500);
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
        app.player()->setLoop(true); // it must not be tried sixty times a second
        int complaints = 0;
        connect(app.player(), &Player::failed, this, [&complaints] { ++complaints; });
        app.player()->play(app.file("broken.mp3"));
        QTRY_VERIFY_WITH_TIMEOUT(!app.player()->isAwake(), 2500);
        QCOMPARE(complaints, 1);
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

    // --- what the others hear ----------------------------------------------

    /// The loudest sample that has reached the virtual microphone meanwhile.
    static double heardByOthers(const std::function<void()> &happens, int ms)
    {
        QTemporaryDir dir;
        const QString file = dir.filePath("heard.wav");
        QProcess recorder;
        recorder.start("pw-record", {"--target", "pipecast_mic_sink", "-P", "{ stream.capture.sink = true }",
                                     "--format", "s16", "--rate", "48000", "--channels", "2", file});
        QTest::qWait(450); // until it is connected
        happens();
        QTest::qWait(ms);
        recorder.terminate();
        recorder.waitForFinished(3000);
        QFile sound(file);
        if (!sound.open(QIODevice::ReadOnly)) {
            return -1;
        }
        const QByteArray data = sound.readAll().mid(44);
        if (data.size() < 48000) {
            return -1; // it has not recorded at all, and silence proves nothing
        }
        int peak = 0;
        for (qsizetype i = 0; i + 1 < data.size(); i += 2) {
            peak = std::max(peak, std::abs(int(qint16(quint8(data[i]) | quint8(data[i + 1]) << 8))));
        }
        return peak / 32768.0;
    }

    /// The promise the whole program rests on, measured at the other end.
    void onlyWhatIsMeantReachesTheMicrophone()
    {
        NEEDS_SOUND;
        App app(true);
        const QString path = app.file("tone.wav");
        writeWav(path, 700, tone(440, 0.5));
        app.library.rescan();
        QVERIFY(app.decoder.acquire(path.toStdString()));
        QTest::qWait(200);
        Player *player = app.player();
        // From silence every time: the tail of the one before would be heard
        // in the next recording.
        const auto heard = [&](const std::function<void()> &happens) {
            player->stopAll();
            QTest::qWait(120);
            return heardByOthers(happens, 500);
        };
        const auto near = [](double got, double wanted) {
            const bool ok = std::abs(got - wanted) <= 0.03;
            if (!ok) {
                qWarning("heard %.3f, expected %.3f", got, wanted);
            }
            return ok;
        };

        QVERIFY(near(heard([&] { player->playPrivately(path); }), 0));
        QVERIFY(near(heard([&] { player->playFromCatalog(path, "x", 1); }), 0));
        QVERIFY(near(heard([&] { player->play(path); }), 0.5));

        // Its own volume, and the one for everybody.
        app.library.find(path)->setGain(0.4f);
        QVERIFY(near(heard([&] { player->play(path); }), 0.2));
        app.settings.setVolumesLinked(false);
        app.settings.setMicVolume(0.5f);
        app.settings.setMonitorVolume(1.0f);
        player->applyVolumes();
        QVERIFY(near(heard([&] { player->play(path); }), 0.1));

        // The overdrive throws both away except the common one, and nothing
        // ever goes past the limit.
        player->setBoost(true);
        const double dirty = heard([&] { player->play(path); });
        player->setBoost(false);
        QVERIFY2(dirty > 0.9 && dirty <= 1.0, qPrintable(QString::number(dirty)));
        app.settings.setMicVolume(1.0f);
        app.settings.setVolumesLinked(true);
    }

    /// How loud it is while it sounds: not the highest sample, which at the
    /// change from one sound to another belongs to both of them.
    static double heldLevel(const std::function<void()> &happens, int ms)
    {
        QTemporaryDir dir;
        const QString file = dir.filePath("held.wav");
        QProcess recorder;
        recorder.start("pw-record", {"--target", "pipecast_mic_sink", "-P", "{ stream.capture.sink = true }",
                                     "--format", "s16", "--rate", "48000", "--channels", "2", file});
        QTest::qWait(450);
        happens();
        QTest::qWait(ms);
        recorder.terminate();
        recorder.waitForFinished(3000);
        QFile sound(file);
        if (!sound.open(QIODevice::ReadOnly)) {
            return -1;
        }
        const QByteArray data = sound.readAll().mid(44);
        std::vector<int> loud;
        for (qsizetype i = 0; i + 1 < data.size(); i += 2) {
            const int v = std::abs(int(qint16(quint8(data[i]) | quint8(data[i + 1]) << 8)));
            if (v > 300) {
                loud.push_back(v);
            }
        }
        if (loud.size() < 4800) {
            return 0;
        }
        std::nth_element(loud.begin(), loud.begin() + long(loud.size() / 2), loud.end());
        return loud[loud.size() / 2] / 32768.0;
    }

    /// "It still plays one sound, and from the start." Measured at the other
    /// end: three presses are three times as loud, one at a time they are not.
    void overlapIsHeard()
    {
        NEEDS_SOUND;
        App app(true);
        const QString path = app.file("steady.wav");
        writeWav(path, 1500, [](double) { return 0.15; }); // adds up exactly, whatever the moment
        app.library.rescan();
        QVERIFY(app.decoder.acquire(path.toStdString()));
        QTest::qWait(200);
        Player *player = app.player();
        const auto thrice = [&](const std::function<void()> &press) {
            player->stopAll();
            QTest::qWait(120);
            return heldLevel([&] {
                for (int i = 0; i < 3; ++i) {
                    press();
                    QTest::qWait(20);
                }
            }, 700);
        };
        const auto near = [](double got, double wanted) {
            const bool ok = std::abs(got - wanted) <= 0.03;
            if (!ok) {
                qWarning("heard %.3f, expected %.3f", got, wanted);
            }
            return ok;
        };
        app.settings.setSingleSoundMode(false);
        QVERIFY(near(thrice([&] { player->play(path); }), 0.45));
        QVERIFY(near(thrice([&] { player->playPhrase(path, "x", 1); }), 0.45));
        app.settings.setSingleSoundMode(true);
        QVERIFY(near(thrice([&] { player->play(path); }), 0.15));
        QVERIFY(near(thrice([&] { player->playPhrase(path, "x", 1); }), 0.15));

        // Pressed more often than the engine has places for: the last press is
        // heard nevertheless, and the end of it all is noticed.
        app.settings.setSingleSoundMode(false);
        for (int i = 0; i < 60; ++i) {
            player->play(app.file("short.wav"));
        }
        const quint64 last = player->latest()->turn;
        QTRY_VERIFY(player->latest() && player->latest()->turn == last && player->latest()->started);
        QTRY_VERIFY_WITH_TIMEOUT(!player->isAwake(), 3000);
        QVERIFY(player->voices().isEmpty());
    }

    /// The other half of the program. A program is heard while its switch is on,
    /// and at no other time.
    void programsAreHeardOnlyWhenChosen()
    {
        NEEDS_SOUND;
        App app(true);
        auto *router = app.find<BroadcastRouter>();
        router->setLevel(100);
        // What was on the air the last time.
        router->setAllowed("Firefox", true);
        router->setAllowed("haruna", true);
        const QString music = app.file("music.wav");
        writeWav(music, 20000, tone(300, 0.5), 8000);
        QProcess program;
        program.start("pw-play", {"-P", "{ application.name = Firefox }", music});
        QTRY_COMPARE(router->apps().size(), 1);

        // It does not go out of its own accord, remembered or not.
        QVERIFY(!router->isEnabled());
        QVERIFY(!router->isOnAir("Firefox"));
        QVERIFY(heardByOthers([] {}, 500) < 0.001);

        router->setOnAir("Firefox", true);
        QCOMPARE(router->onAir(), QStringList{"Firefox"}); // that one and no other
        const double loud = heardByOthers([] {}, 500);
        QVERIFY2(loud > 0.3, qPrintable(QString::number(loud)));
        router->setLevel(50);
        const double half = heardByOthers([] {}, 500);
        QVERIFY2(std::abs(half - loud / 2) < 0.05, qPrintable(QString::number(half)));

        // The last one off is the end of it.
        router->setOnAir("Firefox", false);
        QVERIFY(!router->isEnabled());
        QTest::qWait(150);
        QVERIFY(heardByOthers([] {}, 500) < 0.001);
        // From the tray it is brought back, and taken away, in one go.
        router->setEnabled(true);
        QCOMPARE(router->onAir(), QStringList{"Firefox"});
        QVERIFY(heardByOthers([] {}, 500) > 0.1);
        // Its switch does not vanish with its sound.
        program.terminate();
        program.waitForFinished(2000);
        QTest::qWait(200);
        QCOMPARE(router->apps().size(), 1);
        QCOMPARE(router->apps().first().streams, 0);
        router->setEnabled(false);
        QVERIFY(router->apps().isEmpty());
        router->setAllowed("Firefox", false);
    }

    /// Adding a sound used to consist mostly of turning it down.
    void newSoundIsBroughtToItsNeighbours()
    {
        NEEDS_SOUND;
        App app(true);
        for (int i = 0; i < 5; ++i) {
            writeWav(app.dir.filePath(QStringLiteral("old%1.wav").arg(i)), 800, tone(997, 0.5));
        }
        app.library.rescan();
        app.library.takeNewcomers();
        for (int i = 0; i < 5; ++i) {
            app.library.find(app.dir.filePath(QStringLiteral("old%1.wav").arg(i)))->setGain(0.2f);
        }
        app.library.save();
        app.settings.setLevelNewSounds(true);

        // Twice as quiet as the others were, so it needs twice their volume.
        writeWav(app.file("new.wav"), 800, tone(997, 0.25));
        app.library.rescan();
        QTRY_VERIFY(app.library.find(app.file("new.wav"))->gain() != 1.0f);
        QVERIFY2(std::abs(app.library.find(app.file("new.wav"))->gain() - 0.4f) < 0.03f,
                 qPrintable(QString::number(app.library.find(app.file("new.wav"))->gain())));
        QCOMPARE(app.library.find(app.dir.filePath("old0.wav"))->gain(), 0.2f);

        // Measuring takes a moment. A volume set by hand in it is not touched.
        writeWav(app.file("mine.wav"), 800, tone(997, 0.25));
        app.library.rescan();
        app.library.find(app.file("mine.wav"))->setGain(0.7f);
        QTRY_VERIFY(app.find<WaveCache>()->get(app.file("mine.wav")));
        QTest::qWait(50);
        QCOMPARE(app.library.find(app.file("mine.wav"))->gain(), 0.7f);
    }
};

QTEST_MAIN(Playback)
#include "playback.moc"
