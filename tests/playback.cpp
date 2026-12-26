// What is heard. Runs only through tests/with-private-pipewire.sh (ctest does
// that): none of it may reach the real microphone.

#include "support.h"

#include "audio/BroadcastMixer.h"
#include "audio/BroadcastRouter.h"
#include "audio/WaveCache.h"
#include "input/KeyNames.h"
#include "ui/AirPage.h"
#include "ui/Controls.h"
#include "ui/Equalizer.h"
#include "ui/Frames.h"
#include "ui/PlayerBar.h"
#include "ui/Welcome.h"

#include <QElapsedTimer>
#include <QLabel>
#include <QProcess>
#include <QScopeGuard>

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

        // The overdrive multiplies both, and nothing ever goes past the limit. It
        // used to throw a sound's own volume away, and one at nothing was heard.
        player->setBoost(true);
        QVERIFY(near(heard([&] { player->play(path); }), 0.6));
        app.library.find(path)->setGain(0.05f);
        QVERIFY(near(heard([&] { player->play(path); }), 0.075));
        app.library.find(path)->setGain(0.0f);
        QVERIFY(near(heard([&] { player->play(path); }), 0));
        QVERIFY(player->isPlaying());
        QCOMPARE(player->levelNow(), 0.0); // and nothing burns for it
        app.library.find(path)->setGain(1.0f);
        app.settings.setMicVolume(1.0f);
        player->applyVolumes();
        const double most = heard([&] { player->play(path); });
        QVERIFY2(most > 0.98 && most <= 1.0, qPrintable(QString::number(most)));
        app.settings.setMicVolume(0.0f);
        player->applyVolumes();
        QVERIFY(near(heard([&] { player->play(path); }), 0));
        player->setBoost(false);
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
    /// Played by a key with the window in the tray, a mix used to stay in memory
    /// for good, whether it had come to its end or had been stopped.
    void whatHasBeenHeardIsLetGo()
    {
        NEEDS_SOUND;
        App app(true, [](App &app) {
            writeWav(app.file("mix.wav"), 20000);
            writeWav(app.file("half.wav"), 5000);
            app.decoder.setBudget(1u << 20);
        });
        Player *player = app.player();
        const auto megabytes = [&app] { return double(app.decoder.usedBytes()) / (1 << 20); };
        app.window->hide();

        player->play(app.file("mix.wav"));
        QTRY_VERIFY(megabytes() > 3);
        QTest::qWait(300);
        QVERIFY(player->find(app.file("mix.wav")));
        QVERIFY(megabytes() > 3); // it is being heard
        player->stopAll();
        QTRY_VERIFY(megabytes() < 1);

        // Paused, it is not followed any more, and stopped then it went unnoticed.
        player->play(app.file("mix.wav"));
        QTRY_VERIFY(player->find(app.file("mix.wav")) && player->find(app.file("mix.wav"))->positionMs > 100);
        player->togglePauseAll();
        QTRY_VERIFY(!player->isAwake());
        QVERIFY(megabytes() > 3);
        player->stopFile(app.file("mix.wav"));
        QTRY_VERIFY(megabytes() < 1);
        QTRY_VERIFY(!player->isAwake());

        // And one that has come to its end by itself, with another still playing.
        player->play(app.file("mix.wav"));
        player->play(app.file("half.wav"), 4500);
        QTRY_VERIFY(player->find(app.file("half.wav")));
        QTRY_VERIFY(!player->find(app.file("half.wav")));
        QVERIFY(player->find(app.file("mix.wav")));
        QTRY_VERIFY(megabytes() < 4.5); // the mix alone
        player->stopAll();
        QTRY_VERIFY(megabytes() < 1);
    }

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

        // The overdrive is for them as well, and it does not go past the limit.
        router->setLevel(25);
        const double quiet = heardByOthers([] {}, 500);
        router->setBoost(true);
        const double driven = heardByOthers([] {}, 500);
        QVERIFY2(std::abs(driven - quiet * 6) < 0.05, qPrintable(QStringLiteral("%1 → %2").arg(quiet).arg(driven)));
        router->setLevel(100);
        const double most = heardByOthers([] {}, 500);
        QVERIFY2(most > 0.98 && most <= 1.0, qPrintable(QString::number(most)));
        router->setBoost(false);
        QVERIFY(std::abs(heardByOthers([] {}, 500) - loud) < 0.02);
        router->setLevel(50);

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

    /// What the lamps show is what goes out, and they are dark when nothing does.
    void equaliserShowsWhatGoesOut()
    {
        NEEDS_SOUND;
        App app(true);
        auto *router = app.find<BroadcastRouter>();
        auto *lamps = app.find<AirPage>()->findChild<Equalizer *>();
        router->setLevel(100);
        const auto brightest = [lamps] {
            int best = 0;
            for (int i = 0; i < lamps->columns(); ++i) {
                best = lamps->levelOf(i) > lamps->levelOf(best) ? i : best;
            }
            return best;
        };
        const auto lit = [lamps, brightest] { return lamps->levelOf(brightest()) > 0.05f; };
        app.window->openPlace(Place::Air);
        QTest::qWait(60);
        QVERIFY(!lit());
        for (const double pitch : {220.0, 3000.0}) {
            const QString file = app.dir.filePath(QStringLiteral("tone%1.wav").arg(pitch));
            writeWav(file, 9000, tone(pitch, 0.5));
            QProcess program;
            program.start("pw-play", {"-P", "{ application.name = Firefox }", file});
            QTRY_COMPARE(router->apps().size(), 1);
            QTest::qWait(200);
            QVERIFY(!lit()); // it plays, but it is not on the air
            router->setOnAir("Firefox", true);
            QTRY_VERIFY(lit());
            QTest::qWait(250);
            const double shown = lamps->spectrum().pitchOf(brightest());
            QVERIFY2(shown > pitch / 1.25 && shown < pitch * 1.25, qPrintable(QStringLiteral("%1 for %2").arg(shown).arg(pitch)));
            router->setOnAir("Firefox", false);
            QTRY_VERIFY(!lit()); // it goes out by itself
            program.terminate();
            program.waitForFinished(2000);
            QTRY_VERIFY(router->apps().isEmpty());
        }
        // The sound system lets go of our node in the middle of it. No silence
        // comes after that, nothing comes at all, and the lamps must not be left
        // standing as they were.
        const QString file = app.dir.filePath(QStringLiteral("last.wav"));
        writeWav(file, 9000, tone(700, 0.5));
        QProcess program;
        program.start("pw-play", {"-P", "{ application.name = Firefox }", file});
        QTRY_COMPARE(router->apps().size(), 1);
        router->setOnAir("Firefox", true);
        QTRY_VERIFY(lit());
        const quint32 node = app.graph.findNode(QLatin1String(BroadcastMixer::nodeName()));
        QVERIFY(node);
        QCOMPARE(QProcess::execute("pw-cli", {"destroy", QString::number(node)}), 0);
        QTRY_VERIFY(!lit());
        QVERIFY(router->isOnAir("Firefox"));
        router->setOnAir("Firefox", false);
        program.terminate();
        program.waitForFinished(2000);
        // Nobody looks: nothing is written down for the lamps, let alone counted.
        app.window->openPlace(Place::Sounds);
        router->setAllowed("Firefox", false);
    }

    /// The engine tells where it is once for every portion of sound. Drawn like
    /// that, the playhead stood still for two frames and jumped in the third.
    void playheadGlides()
    {
        NEEDS_SOUND;
        App app(true);
        const QString song = app.file("song.wav");
        writeWav(song, 5000, tone(440, 0.3));
        app.library.rescan();
        QCOMPARE(QProcess::execute("pw-metadata", {"-n", "settings", "0", "clock.force-quantum", "2048"}), 0);
        const auto restore = qScopeGuard([] { QProcess::execute("pw-metadata", {"-n", "settings", "0", "clock.force-quantum", "0"}); });
        app.player()->play(song);
        QTRY_VERIFY(app.player()->find(song)->positionMs > 400);
        QElapsedTimer clock;
        clock.start();
        const qint64 from = app.player()->find(song)->positionMs;
        qint64 before = from;
        qint64 last = 0;
        int stood = 0;
        int jumped = 0;
        int steps = 0;
        while (clock.elapsed() < 1500) {
            QTest::qWait(8);
            app.player()->step();
            const qint64 now = clock.elapsed();
            const qint64 at = app.player()->find(song)->positionMs;
            stood += at <= before;
            jumped += std::abs((at - before) - (now - last)) > 6;
            before = at;
            last = now;
            ++steps;
        }
        QVERIFY(steps > 80);
        QVERIFY2(stood == 0 && jumped < steps / 20, qPrintable(QStringLiteral("%1 steps, stood %2, jumped %3").arg(steps).arg(stood).arg(jumped)));
        QVERIFY2(std::abs((before - from) - last) < 60, qPrintable(QStringLiteral("%1 in %2").arg(before - from).arg(last)));
        // Sent to another place it goes there at once, and does not look back.
        app.player()->seek(song, 4000);
        for (int i = 0; i < 12; ++i) {
            QTest::qWait(8);
            app.player()->step();
            QVERIFY2(app.player()->find(song)->positionMs >= 3990, qPrintable(QString::number(app.player()->find(song)->positionMs)));
        }
    }

    /// The sound comes in portions, and between two of them there is nothing to be
    /// found. The stripe in the slider showed exactly that, and flickered.
    void steadySoundHasASteadyLevel()
    {
        NEEDS_SOUND;
        App app(true);
        auto *router = app.find<BroadcastRouter>();
        router->setLevel(100);
        const QString music = app.file("music.wav");
        writeWav(music, 9000, tone(300, 0.5));
        app.window->openPlace(Place::Air);
        QProcess program;
        program.start("pw-play", {"-P", "{ application.name = Firefox }", music});
        QTRY_COMPARE(router->apps().size(), 1);
        // As large as the portions are on a real system with a microphone in it.
        // Here they would follow our own streams, which ask for small ones, and
        // every glance would find something.
        const auto portions = [](const char *frames) {
            return QProcess::execute("pw-metadata", {"-n", "settings", "0", "clock.force-quantum", frames});
        };
        QCOMPARE(portions("2048"), 0);
        const auto restore = qScopeGuard([&portions] { portions("0"); });
        std::vector<float> levels;
        connect(router, &BroadcastRouter::levelChanged, this, [&levels](float level) { levels.push_back(level); });
        router->setOnAir("Firefox", true);
        QTRY_VERIFY(!levels.empty() && levels.back() > 0.45f);
        levels.clear();
        QTest::qWait(1500);
        QVERIFY(levels.size() > 40);
        const auto [least, most] = std::minmax_element(levels.begin(), levels.end());
        QVERIFY2(*least > *most * 0.9f, qPrintable(QStringLiteral("%1…%2").arg(*least).arg(*most)));
        // Steady, and still not stuck.
        program.terminate();
        program.waitForFinished(2000);
        QTRY_VERIFY(levels.back() < 0.01f);
        router->setOnAir("Firefox", false);
        router->setAllowed("Firefox", false);
    }

    /// The strip in the bar shows what Pipecast plays, by the recording: turned
    /// down to four per cent there is as much to see. It goes out with the sound
    /// and lets the program sleep.
    void lampsInTheBarFollowTheSound()
    {
        NEEDS_SOUND;
        App app(true);
        app.window->resize(1500, 820);
        QTest::qWait(50);
        Equalizer *lamps = app.find<PlayerBar>()->lamps();
        const auto brightest = [lamps] {
            int best = 0;
            for (int i = 0; i < lamps->columns(); ++i) {
                best = lamps->levelOf(i) > lamps->levelOf(best) ? i : best;
            }
            return best;
        };
        const auto lit = [lamps, brightest] { return lamps->levelOf(brightest()) > 0.05f; };
        QVERIFY(lamps->isVisible() && !lit());
        const QString song = app.file("song.wav");
        writeWav(song, 6000, tone(440, 0.5));
        app.library.rescan();
        app.library.find(song)->setGain(0.04f);
        app.player()->play(song);
        QTRY_VERIFY(lit());
        QTest::qWait(300);
        QVERIFY(lamps->levelOf(brightest()) > 0.6f);
        const double shown = lamps->spectrum().pitchOf(brightest());
        QVERIFY2(shown > 440 / 1.25 && shown < 440 * 1.25, qPrintable(QString::number(shown)));
        app.player()->setPaused(song, true);
        QTRY_VERIFY(!lit());
        QTRY_VERIFY(!app.player()->isAwake());
        app.player()->setPaused(song, false);
        QTRY_VERIFY(lit());
        app.player()->stopAll();
        QTRY_VERIFY(!lit());
        QTRY_VERIFY(!app.player()->isAwake());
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

    /// "What are these sources?" Vesktop, sharing a screen with its sound, copies every
    /// program into a sink of its own, and the copies stood in the list as programs.
    /// What they had to say is said at the program itself: it is heard already.
    void copiesForASharedScreenAreNoPrograms()
    {
        NEEDS_SOUND;
        App app(true);
        app.window->openPlace(Place::Air);
        auto *router = app.find<BroadcastRouter>();
        const auto keys = [router] {
            QStringList all;
            for (const AudioApp &one : router->apps()) {
                all << one.key;
            }
            return all;
        };
        const auto words = [&app] {
            for (QAbstractButton *row : app.find<AirPage>()->findChildren<QAbstractButton *>()) {
                if (row->text() == QStringLiteral("Firefox")) {
                    return row->accessibleDescription();
                }
            }
            return QStringLiteral("no such row");
        };
        writeWav(app.file("film.wav"), 9000, tone(440, 0.3));
        QProcess film;
        film.start(QStringLiteral("pw-play"), {QStringLiteral("-P"),
            QStringLiteral("{ application.name = Firefox node.name = film }"), app.file("film.wav")});
        QProcess copy;
        copy.start(QStringLiteral("pw-loopback"),
            {QStringLiteral("--capture-props={ node.name = venmic-loopback-capture-1-2 node.autoconnect = false }"),
             QStringLiteral("--playback-props={ node.name = venmic-loopback-playback-1-2 }")});
        const auto end = qScopeGuard([&] {
            FakeMicrophone::end(film);
            FakeMicrophone::end(copy);
        });
        QTRY_VERIFY(app.graph.findNode(QStringLiteral("venmic-loopback-playback-1-2")) != 0);
        const auto ports = [&app](const char *node, bool out) {
            const quint32 id = app.graph.findNode(QLatin1String(node));
            return out ? app.graph.outputPorts(id) : app.graph.inputPorts(id);
        };
        QTRY_VERIFY(ports("film", true).size() == 2 && ports("venmic-loopback-capture-1-2", false).size() == 2);
        QTRY_COMPARE(keys(), QStringList(QStringLiteral("Firefox")));
        QCOMPARE(words(), QString()); // nobody is being shown anything yet

        for (int i = 0; i < 2; ++i) {
            app.graph.link(ports("film", true).at(i), ports("venmic-loopback-capture-1-2", false).at(i));
        }
        QTRY_COMPARE(words(), QStringLiteral("heard with the screen already"));
        QCOMPARE(keys(), QStringList(QStringLiteral("Firefox")));
        FakeMicrophone::end(copy); // the screen is not shared any more
        QTRY_COMPARE(words(), QString());
        QCOMPARE(keys(), QStringList(QStringLiteral("Firefox")));
    }

    /// Whether this node is there, in the PipeWire of the tests.
    static bool isThere(const App &app, const char *node) { return app.graph.findNode(QLatin1String(node)) != 0; }

    /// The microphone of the first steps is the real one at every moment: how far
    /// its way is open, whose voice lights the lamps, and who is listening.
    void firstStepsShowTheMicrophoneAsItIs()
    {
        NEEDS_SOUND;
        const auto restore = qScopeGuard([] { putMicrophones({}); });
        putMicrophones({QStringLiteral("alsa.usb\tHeadset"), QStringLiteral("alsa.pci\tBuilt in")});
        App app(true, [](App &a) { a.settings.setWelcomed(false); });
        auto *page = app.find<Welcome>();
        auto *lamps = page->findChild<Equalizer *>();
        const auto says = [page](const char *text) {
            const QList<QLabel *> all = page->findChildren<QLabel *>();
            return std::any_of(all.begin(), all.end(), [&](QLabel *l) { return l->isVisible() && l->text() == QLatin1String(text); });
        };
        const auto lit = [lamps] {
            float most = 0;
            for (int i = 0; i < lamps->columns(); ++i) {
                most = std::max(most, lamps->levelOf(i));
            }
            return most;
        };
        page->go(Welcome::Microphone);
        QTRY_VERIFY(says("Such a microphone has to be set up once"));
        QTRY_COMPARE(lit(), 0.0f); // the run of light at the beginning is over
        QVERIFY(!isThere(app, "pipecast_lamps")); // there is nothing to listen to

        // An ordinary one is there too, it comes first in the system, and it is
        // silent: whoever listens to the wrong one hears nothing.
        QProcess ordinary;
        ordinary.start(QStringLiteral("pw-loopback"),
                       {QStringLiteral("--capture-props={ target.object = test_headphones stream.capture.sink = true }"),
                        QStringLiteral("--playback-props={ node.name = alsa.usb media.class = Audio/Source "
                                       "priority.session = 3000 }")});
        const auto unplug = qScopeGuard([&ordinary] { FakeMicrophone::end(ordinary); });
        QTRY_VERIFY(isThere(app, "alsa.usb"));
        FakeMicrophone microphone;
        microphone.plugIn();
        QTRY_COMPARE(app.mic.lastStatus(), VirtualMic::Status::NoPassthrough);
        QTRY_VERIFY(isThere(app, "pipecast_lamps"));
        const QString voice = app.file("voice.wav");
        writeWav(voice, 6000, tone(997, 0.4));
        microphone.speak(voice);
        QTRY_VERIFY(says("Now choose it as the microphone in Discord or in a game"));
        QTest::qWait(1500); // past the run of light
        QVERIFY2(lit() > 0.3f, qPrintable(QString::number(lit())));
        // Our own lamps are nobody who listens.
        QVERIFY(app.mic.listeners().isEmpty());

        microphone.listen(QStringLiteral("Discord"));
        QTRY_VERIFY(says("Everything is in its place"));
        QVERIFY(says("Discord is listening to it already"));
        QCOMPARE(app.mic.listeners(), QStringList(QStringLiteral("Discord")));
        FakeMicrophone::end(microphone.listener);
        QTRY_VERIFY(app.mic.listeners().isEmpty());
        // The engine inside most voice chats does not say whose it is.
        microphone.listen(QStringLiteral("WEBRTC VoiceEngine"));
        QTRY_COMPARE(app.mic.listeners(), QStringList(QStringLiteral("a voice chat")));

        FakeMicrophone::end(microphone.voice);
        QTRY_COMPARE_WITH_TIMEOUT(lit(), 0.0f, 4000); // silence is dark

        // It is listened to while it is looked at, and only then.
        const auto listensOnlyHere = [&](const std::function<void()> &away, const std::function<void()> &back) {
            away();
            QTRY_VERIFY(!isThere(app, "pipecast_lamps"));
            back();
            QTRY_VERIFY(isThere(app, "pipecast_lamps"));
        };
        listensOnlyHere([&] { page->go(Welcome::Keys); }, [&] { page->go(Welcome::Microphone); });
        listensOnlyHere([&] { app.window->hide(); }, [&] { app.window->show(); });
        listensOnlyHere([&] { app.window->resize(500, 460); }, [&] { app.window->resize(880, 700); });
        app.window->openPlace(Place::Sounds);
        QTRY_VERIFY(!isThere(app, "pipecast_lamps"));
        QTRY_VERIFY(Frames::pace().isResting()); // and nothing goes on behind the back
    }

    /// Another microphone is plugged in while one is choosing: it is there to be
    /// chosen, without a word about looking again.
    void pluggedInMicrophoneAppears()
    {
        NEEDS_SOUND;
        const auto restore = qScopeGuard([] { putMicrophones({}); });
        putMicrophones({});
        App app(true, [](App &a) { a.settings.setWelcomed(false); });
        auto *page = app.find<Welcome>();
        page->go(Welcome::Microphone);
        auto *source = page->findChild<Choice *>();
        QAbstractButton *put = nullptr;
        for (QAbstractButton *b : page->findChildren<QAbstractButton *>()) {
            put = b->text() == QStringLiteral("Set it up") ? b : put;
        }
        QTRY_VERIFY(app.mic.lastStatus() == VirtualMic::Status::Missing);
        QVERIFY(!source->isVisible() && put && !put->isEnabled()); // out of nothing it is not made
        QTest::keyClick(page, Qt::Key_Return); // and one is not stuck at it
        QCOMPARE(page->step(), Welcome::Keys);
        page->go(Welcome::Microphone);
        putMicrophones({QStringLiteral("alsa.usb\tHeadset")});
        QProcess device;
        device.start(QStringLiteral("pw-loopback"),
                     {QStringLiteral("--playback-props={ node.name = alsa.usb media.class = Audio/Source }")});
        QTRY_VERIFY(source->isVisible());
        QCOMPARE(source->currentText(), QStringLiteral("Headset"));
        QVERIFY(put->isEnabled());
        putMicrophones({});
        FakeMicrophone::end(device);
        QTRY_VERIFY(!source->isVisible());
    }

    /// Our own script puts the microphone in place, in a home of the tests, and a
    /// stand-in for systemd brings it up.
    void microphoneIsSetUpByAButton()
    {
        NEEDS_SOUND;
        const auto restore = qScopeGuard([path = qgetenv("PATH")] {
            qputenv("PATH", path);
            putMicrophones({});
        });
        putMicrophones({QStringLiteral("alsa.usb\tHeadset"), QStringLiteral("alsa.pci\tBuilt in")});
        QTemporaryDir tools;
        const QByteArray at = tools.path().toUtf8();
        FakeRelease::put(tools.filePath(QStringLiteral("systemctl")),
                         "#!/bin/bash\necho \"$*\" >> " + at + "/asked\n[ -e " + at + "/works ] || { echo 'No bus here' >&2; exit 1; }\n"
                         "case \"$*\" in *'enable --now'*) touch " + at + "/up;; *is-active*) exit 3;; esac\n");
        // As the real one, it lists the new microphone once the service is up.
        FakeRelease::put(tools.filePath(QStringLiteral("pactl")),
                         "#!/bin/bash\n[ \"$*\" = 'list short sources' ] && { [ -e " + at + "/up ] && printf '9\\tpipecast_mic\\n'; exit 0; }\n"
                         "exec \"$XDG_RUNTIME_DIR/bin/pactl\" \"$@\"\n");
        qputenv("PATH", at + ":" + qgetenv("PATH"));

        App app(true, [](App &a) { a.settings.setWelcomed(false); });
        auto *page = app.find<Welcome>();
        page->go(Welcome::Microphone);
        const auto said = [page] {
            QStringList all;
            for (QLabel *l : page->findChildren<QLabel *>()) {
                if (l->isVisible()) {
                    all << l->text();
                }
            }
            return all;
        };
        const auto press = [page](const char *text) {
            for (QAbstractButton *b : page->findChildren<QAbstractButton *>()) {
                if (b->text() == QLatin1String(text) && b->isVisible() && b->isEnabled()) {
                    b->click();
                    return true;
                }
            }
            return false;
        };
        auto *source = page->findChild<Choice *>();
        QCOMPARE(source->currentText(), QStringLiteral("Headset")); // the system's own choice
        source->setCurrentIndex(1);
        Q_EMIT source->activated(1);
        QVERIFY(VirtualMic::configuredSource().isEmpty()); // only the button does anything
        QTRY_VERIFY(app.mic.lastStatus() == VirtualMic::Status::Missing);
        QVERIFY(press("Set it up"));
        QVERIFY(said().contains(QStringLiteral("Setting up the microphone")));
        QVERIFY(!press("Set it up")); // once is enough
        QTRY_VERIFY(said().contains(QStringLiteral("It did not work: No bus here")));

        QFile works(tools.filePath(QStringLiteral("works")));
        QVERIFY(works.open(QIODevice::WriteOnly));
        works.close();
        QVERIFY(press("Once more"));
        QTRY_VERIFY(QFile::exists(tools.filePath(QStringLiteral("up"))));
        // The bridge may connect the voice at once: this is not the start of a session.
        QVERIFY(QFile::exists(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation)
                              + QStringLiteral("/pipecast-bridge-now")));
        FakeMicrophone microphone;
        microphone.plugIn();
        QTRY_VERIFY(said().contains(QStringLiteral("Connecting the voice")));
        const QString voice = app.file("voice.wav");
        writeWav(voice, 20000, tone(997, 0.4));
        microphone.speak(voice);
        QTRY_VERIFY(said().contains(QStringLiteral("Now choose it as the microphone in Discord or in a game")));
        QTRY_VERIFY_WITH_TIMEOUT(!app.mic.isInstalling(), 9000);
        QCOMPARE(VirtualMic::configuredSource(), QStringLiteral("alsa.pci"));
        for (const char *file : {"systemd/user/pipecast-virtualmic.service", "systemd/user/pipecast-micbridge.service"}) {
            QVERIFY2(QFile::exists(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
                                   + QLatin1Char('/') + QLatin1String(file)), file);
        }

        // Another source, with everything in place: at once, and the bridge anew.
        source->setCurrentIndex(0);
        Q_EMIT source->activated(0);
        QCOMPARE(VirtualMic::configuredSource(), QStringLiteral("alsa.usb"));
        QFile asked(tools.filePath(QStringLiteral("asked")));
        QVERIFY(asked.open(QIODevice::ReadOnly));
        QVERIFY(asked.readAll().endsWith("--user restart pipecast-micbridge\n"));
    }
};

QTEST_MAIN(Playback)
#include "playback.moc"
