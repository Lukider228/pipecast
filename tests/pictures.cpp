// Not a test but a camera: photographs the program over sounds made up here.
//
//   PIPECAST_PICTURES=<folder> tests/with-private-pipewire.sh build/test-pictures
//
// PIPECAST_TRANSLATION=<file.qm> takes them in another language. The rows can
// be run side by side: "test-pictures take:looks".

#include "support.h"

#include "audio/BroadcastRouter.h"
#include "audio/WaveCache.h"
#include "input/KeyNames.h"
#include "net/UpdateChecker.h"
#include "net/Updater.h"
#include "ui/CatalogPage.h"
#include "ui/ColourPicker.h"
#include "ui/Controls.h"
#include "ui/MasterVolume.h"
#include "ui/PicturePicker.h"
#include "ui/SearchField.h"
#include "ui/SettingsPage.h"
#include "ui/Sidebar.h"
#include "ui/SoundPanel.h"
#include "ui/SpeechPage.h"
#include "ui/Welcome.h"

#include <QAbstractItemView>
#include <QLinearGradient>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QScrollArea>
#include <QTranslator>

using namespace sp;

class Pictures : public QObject {
    Q_OBJECT

    using Shape = std::function<double(double)>;
    /// Something at every pitch, or the equaliser would have nothing to show.
    static double noise(double t)
    {
        const double hiss = std::sin(t * 48000 * 12.9898) * 43758.5453;
        return 0.55 * std::sin(t * 9181.7) * std::sin(t * 4781.3 + 1) + 0.45 * ((hiss - std::floor(hiss)) * 2 - 1);
    }
    static Shape beats(double rate, double decay, double loud)
    {
        return [=](double t) { return loud * std::exp(-decay * std::fmod(t * rate, 1.0)) * noise(t); };
    }
    static Shape speech(double seed, double loud)
    {
        return [=](double t) {
            const double word = std::max(0.0, std::sin(t * 3.1 + seed)) * std::abs(std::sin(t * 11 + seed * 2));
            return loud * (t > 15 ? 1.0 : 0.45) * word * noise(t);
        };
    }

    /// A tune of our own with something in it at every pitch: a kick, a bass,
    /// chords, a run of high notes, cymbals.
    static double tune(double t)
    {
        const auto wave = [](double pitch, double at, int harmonics) {
            double sum = 0;
            for (int k = 1; k <= harmonics; ++k) {
                sum += std::sin(2 * M_PI * pitch * k * at) / k;
            }
            return sum;
        };
        const double beat = t * 124 / 60;
        const double inBeat = std::fmod(beat, 1.0) * 60 / 124;
        const int bar = int(beat / 4) % 4;
        const double root = std::array{55.0, 65.41, 49.0, 73.42}[size_t(bar)];
        const double hiss = std::sin(t * 48000 * 12.9898) * 43758.5453;
        const double noise = (hiss - std::floor(hiss)) * 2 - 1;
        const double duck = 1 - 0.7 * std::exp(-inBeat * 9);
        double sum = 0.75 * std::sin(2 * M_PI * (48 * inBeat + 3 * (1 - std::exp(-inBeat * 32)))) * std::exp(-inBeat * 7);
        sum += 0.20 * duck * wave(root, t, 9);
        for (const double third : {4.0, 4.8, 6.0}) {
            sum += 0.05 * duck * wave(root * third, t, 12);
        }
        const double sixteenth = std::fmod(beat * 4, 1.0);
        sum += 0.09 * std::exp(-sixteenth * 3) * wave(root * std::array{8.0, 12.0, 16.0, 19.2}[size_t(int(beat * 4) % 4)], t, 6);
        const double eighth = std::fmod(beat * 2 + 1, 2.0);
        sum += 0.16 * noise * std::exp(-eighth * 9);
        if (int(beat) % 2) {
            sum += 0.3 * noise * std::exp(-inBeat * 16);
        }
        return sum * 0.8;
    }

    static void makeSounds(App &a)
    {
        for (const char *c : {"music", "phonk", "TF2 Engi", "TTS"}) {
            QDir(a.dir.path()).mkdir(QLatin1String(c));
        }
        const auto make = [&a](const char *name, int ms, const Shape &f) {
            writeWav(a.dir.filePath(QString::fromUtf8(name) + QStringLiteral(".wav")), ms, f, 8000);
        };
        make("Тарзан", 5600, [](double t) { return 0.7 * std::min(1.0, t * 8) * noise(t); });
        make("Здравствуйте, это доставка", 1600, speech(0.4, 1.6));
        make("Vine boom", 1300, beats(0.5, 5, 0.98));
        make("Vine boom bass boost", 3500, [](double t) { return 1.6 * std::exp(-0.4 * t) * noise(t); });
        make("Boowomp", 600, beats(3, 4, 0.6));
        make("Bark fart", 1000, beats(2, 6, 0.6));
        make("Нет", 1500, beats(0.7, 9, 0.5));
        make("final_final_2 (1)", 10700, beats(2.5, 1.2, 0.8));
        make("Ты кто такой?", 13300, speech(2, 1.4));
        make("Монолог Сизифа-Прайма (Смерть)", 29000, speech(1.3, 1.1));
        make("Trigger", 1600, beats(4, 2, 0.6));
        make("Всё на дно", 20000, [](double t) { return 1.4 * (0.6 + 0.4 * std::sin(t)) * noise(t); });
        make("Сирена корабельная", 24500, [](double t) { return 0.6 * std::max(0.0, std::sin(t * 1.55)) * noise(t); });
        make("Эль Мачо!", 8800, speech(4, 1.2));
        make("Аплодисменты в большом зале", 43000, speech(0.1, 0.9));
        make("Chicken on tree screaming", 5700, beats(0.3, 1, 0.7));
        make("Fnaf 2 hallway", 10700, beats(6, 1, 0.5));
        make("music/Betrayal", 60000, beats(1.1, 1.4, 1.0));
        make("music/Skibidi or not", 50000, beats(2.2, 2, 0.9));
        make("phonk/Matadora (slowed)", 55000, beats(0.8, 0.9, 1.2));
        make("TF2 Engi/Этот солдат — шпион", 1600, speech(1, 1.2));
        make("TTS/Да", 900, speech(1, 1.2));
        const QString p = QLatin1String(kSoundActionPrefix);
        const auto path = [&a](const char *name) {
            return a.dir.filePath(QString::fromUtf8(name) + QStringLiteral(".wav"));
        };
        a.settings.setHotkeyBindings({{"stop-all", "82"},
            {p + path("Тарзан"), "75"}, {p + path("Vine boom"), "71"},
            {p + path("Vine boom bass boost"), "72"}, {p + path("Boowomp"), "79"},
            {p + path("Bark fart"), "80"}, {p + path("Сирена корабельная"), "81"},
            {p + path("Всё на дно"), "76"}});
        a.settings.setSoundFolder(a.dir.path());
    }

    QString m_out = qEnvironmentVariable("PIPECAST_PICTURES");
    QTranslator m_translator;

private Q_SLOTS:
    void initTestCase()
    {
        if (m_out.isEmpty()) {
            QSKIP("set PIPECAST_PICTURES to a folder");
        }
        QStandardPaths::setTestModeEnabled(!haveSound());
        const QString translation = qEnvironmentVariable("PIPECAST_TRANSLATION");
        if (!translation.isEmpty()) {
            QVERIFY(m_translator.load(translation));
            QCoreApplication::installTranslator(&m_translator);
        }
    }

    /// The pictures for the README and for the software centres:
    ///     PIPECAST_PICTURES=data/screenshots … test-pictures showcase
    /// The names are made up and in English, and the sounds are noise.
    void showcase()
    {
        NEEDS_SOUND;
        // PIPECAST_LOOK: the same pictures in another theme, with its name before theirs.
        const QString look = qEnvironmentVariable("PIPECAST_LOOK");
        Theme::set(look);
        FakeKeyService keys;
        App app(true, [](App &a) {
            const auto make = [&a](const char *name, int ms, const Shape &shape, int rate = 8000) {
                writeWav(a.file(name), ms, shape, rate);
            };
            for (const char *folder : {"Games", "Memes", "Music", "Voices"}) {
                QDir(a.dir.path()).mkdir(QLatin1String(folder));
            }
            make("Air horn.wav", 2100, [](double t) { return 0.9 * (std::fmod(t, 0.7) < 0.5) * noise(t); });
            make("Applause.wav", 9400, [](double t) { return 1.1 * std::min(1.0, t) * std::exp(-0.18 * t) * noise(t); }, kSampleRate);
            make("Boing.wav", 1300, beats(0.8, 4, 0.9));
            make("Bruh.wav", 900, speech(1, 1.6));
            make("Church bell.wav", 14000, beats(0.4, 2.2, 1.1));
            make("Crickets.wav", 12600, beats(3.2, 5, 0.5));
            make("Dial-up modem.wav", 27000, [](double t) { return (0.35 + 0.5 * std::abs(std::sin(t * 0.7))) * noise(t); }, kSampleRate);
            make("Drum roll.wav", 5200, [](double t) { return std::min(1.3, 0.2 + t * 0.24) * noise(t); });
            make("Evil laugh.wav", 4300, speech(0.6, 1.8));
            make("Foghorn.wav", 7700, [](double t) { return 1.2 * std::max(0.0, std::sin(t * 1.3)) * noise(t); });
            make("Metal pipe falling.wav", 3100, beats(1.2, 3.4, 1.4));
            make("Record scratch.wav", 1100, beats(3, 2, 1.0));
            make("Rimshot.wav", 1900, beats(2.1, 7, 1.2));
            make("Rooster.wav", 2600, speech(2.2, 1.5));
            make("Sad trombone.wav", 4100, [](double t) { return 1.1 * std::abs(std::sin(t * 3.0)) * std::exp(-0.12 * t) * noise(t); });
            make("Siren.wav", 15500, [](double t) { return 0.8 * std::max(0.0, std::sin(t * 1.55)) * noise(t); }, kSampleRate);
            make("Tarzan yell.wav", 5600, speech(0.2, 1.4));
            make("Vine boom.wav", 1500, beats(0.5, 5, 1.6), kSampleRate);
            make("Wilhelm scream.wav", 1200, speech(1.1, 1.9));
            make("Wolf howl.wav", 6300, [](double t) { return 1.2 * std::sin(std::min(M_PI, t * 0.55)) * noise(t); });
            for (const char *other : {"Games/Game over.wav", "Memes/Nope.wav", "Music/Lo-fi loop.wav", "Voices/Hello there.wav"}) {
                make(other, 2000, speech(1, 1));
            }
            const auto key = [&a](const char *name) { return QLatin1String(kSoundActionPrefix) + a.file(name); };
            a.settings.setHotkeyBindings({{"stop-all", "82"}, {key("Air horn.wav"), "71"}, {key("Applause.wav"), "72"},
                {key("Vine boom.wav"), "73"}, {key("Metal pipe falling.wav"), "75"}, {key("Siren.wav"), "76"},
                {key("Sad trombone.wav"), "77"}, {key("Drum roll.wav"), "79"}});
            a.settings.setSoundFolder(a.dir.path());
        });
        app.window->findChild<QWidget *>(QStringLiteral("trouble"))->hide();
        app.window->resize(1440, 860);
        QTRY_VERIFY_WITH_TIMEOUT(!app.find<WaveCache>()->isBusy(), 25000);
        const auto shot = [&](const char *name) {
            QCoreApplication::processEvents();
            QVERIFY(app.window->grab().save(m_out + QLatin1Char('/') + (look.isEmpty() ? look : look + QLatin1Char('-'))
                                            + QLatin1String(name) + QStringLiteral(".png")));
        };
        const QString siren = app.file("Siren.wav");
        app.library.find(siren)->setGain(0.7f);
        app.library.find(siren)->addCuePoint({QStringLiteral("second wave"), 4200});
        QTest::qWait(500);
        app.player()->play(app.file("Applause.wav"), 1500);
        app.player()->play(app.file("Vine boom.wav"));
        app.player()->play(app.file("Vine boom.wav"));
        app.player()->play(siren, 8200);
        QTest::qWait(450);
        shot("main");
        for (QWidget *row : app.find<Sidebar>()->findChildren<QWidget *>()) {
            if (!look.isEmpty() && row->isVisible() && row->accessibleName() == QCoreApplication::translate("sp::MainWindow", "All sounds")) {
                App::press(row, {60, 15}); // where sounds of several categories stand together
                QTest::qWait(400);
                shot("all");
                break;
            }
        }
        app.grid()->setStyle(SoundGrid::Style::Rows);
        QTest::qWait(450);
        shot("rows");
        app.grid()->setStyle(SoundGrid::Style::Tiles);
        app.player()->stopAll();
        if (look.isEmpty()) {
            // One window in several themes at once. Everything stands still in the
            // meantime, or the pieces would not fit together.
            app.player()->play(app.file("Church bell.wav"), 6000);
            app.player()->play(app.file("Foghorn.wav"), 3000);
            app.player()->play(app.file("Sad trombone.wav"), 1500);
            app.player()->play(siren, 8200);
            QTest::qWait(450);
            app.player()->togglePauseAll();
            QTest::qWait(700);
            QImage all(app.window->size(), QImage::Format_RGB32);
            const QStringList ids = {"pine", "lboard", "neon", "blurple", "lavender"};
            for (qsizetype i = 0; i < ids.size(); ++i) {
                Theme::set(ids.at(i));
                Theme::apply(*qApp);
                QTest::qWait(400);
                const qreal wide = qreal(all.width()) / qreal(ids.size());
                const auto edge = [&](qsizetype at) { return at == 0 ? -200.0 : at == ids.size() ? all.width() + 200.0 : wide * qreal(at); };
                QPainterPath piece;
                piece.addPolygon(QPolygonF({{edge(i) + 90, 0}, {edge(i + 1) + 90, 0},
                                            {edge(i + 1) - 90, qreal(all.height())}, {edge(i) - 90, qreal(all.height())}}));
                QPainter painter(&all);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setClipPath(piece);
                painter.drawPixmap(0, 0, app.window->grab());
            }
            QVERIFY(all.save(m_out + QStringLiteral("/themes.png")));
            Theme::set({});
            Theme::apply(*qApp);
            app.player()->stopAll();
        }
        app.player()->play(app.file("Dial-up modem.wav"), 12000);
        for (QAbstractButton *b : app.window->findChildren<QAbstractButton *>()) {
            if (b->text() == QStringLiteral("×6")) {
                b->click();
                QTest::qWait(1700);
                shot("overdrive");
                b->click();
            }
        }
        app.player()->stopAll();
        QTest::qWait(700);
        QTemporaryDir elsewhere;
        const QString music = elsewhere.filePath(QStringLiteral("tune.wav"));
        writeWav(music, 8000, &Pictures::tune);
        QProcess program;
        program.start(QStringLiteral("pw-play"),
                      {QStringLiteral("-P"), QStringLiteral("{ application.name = Firefox }"), music});
        app.window->openPlace(Place::Air);
        QTest::qWait(700);
        app.find<BroadcastRouter>()->setOnAir(QStringLiteral("Firefox"), true);
        QTest::qWait(1650);
        shot("relay");
        app.find<BroadcastRouter>()->setOnAir(QStringLiteral("Firefox"), false);
        program.terminate();
        program.waitForFinished(1000);
        app.window->resize(1200, 760);
        app.window->openPlace(Place::Settings);
        app.find<SettingsPage>()->openSection(SettingsPage::Looks);
        QTest::qWait(500);
        shot("settings");

        // The first steps, at the microphone: a voice in it and somebody listening.
        putMicrophones({QStringLiteral("alsa_input.usb\tUSB microphone")});
        FakeMicrophone microphone;
        microphone.plugIn();
        const QString voice = app.dir.filePath(QStringLiteral("Voices/voice.wav"));
        writeWav(voice, 20000, [](double t) {
            // Something like a voice: a low note with all that rings above it, less and less of it.
            const double word = std::max(0.0, std::sin(t * 3.1)) * std::abs(std::sin(t * 9));
            double sum = 0.25 * noise(t) * std::max(0.0, std::sin(t * 5));
            for (int k = 1; k < 34; ++k) {
                const double pitch = 128 * k * (1 + 0.02 * std::sin(t * 4));
                const double formants = std::exp(-std::pow((pitch - 620) / 420, 2)) + 0.6 * std::exp(-std::pow((pitch - 1700) / 600, 2)) + 0.3 * std::exp(-std::pow((pitch - 2900) / 700, 2)) + 0.05;
                sum += formants * std::sin(2 * M_PI * pitch * t);
            }
            return 0.16 * word * sum;
        }, kSampleRate);
        microphone.speak(voice);
        microphone.listen(QStringLiteral("Discord"));
        Q_EMIT app.find<SettingsPage>()->welcomeRequested();
        app.find<Welcome>()->go(Welcome::Microphone);
        QTRY_COMPARE_WITH_TIMEOUT(app.mic.listeners(), QStringList(QStringLiteral("Discord")), 5000);
        QTest::qWait(3100);
        shot("first-steps");
    }

    void take_data()
    {
        QTest::addColumn<QString>("what");
        for (const char *what : {"sounds", "places", "looks", "shapes", "menus", "catalog", "motion", "site", "overdrive", "screen", "picker", "update", "welcome"}) {
            QTest::newRow(what) << QString::fromLatin1(what);
        }
    }

    void take()
    {
        NEEDS_SOUND;
        QFETCH(QString, what);
        // Without a desktop there is no icon theme either.
        QIcon::setThemeSearchPaths({QStringLiteral("/usr/share/icons")});
        QIcon::setThemeName(QStringLiteral("breeze-dark"));
        QIcon::setFallbackThemeName(QStringLiteral("hicolor"));
        Theme::set(qEnvironmentVariable("PIPECAST_LOOK"));
        FakeKeyService keys;
        if (what == QLatin1String("welcome")) {
            // As a newcomer sees them: no microphone yet, no keys, not a single sound.
            putMicrophones({QStringLiteral("alsa_input.usb\tHyperX QuadCast")});
            App fresh(true, [](App &a) { a.settings.setWelcomed(false); });
            auto *page = fresh.find<Welcome>();
            for (int step = 0; step < 4; ++step) {
                page->go(step);
                QTest::qWait(step == 0 ? 1700 : 500);
                QVERIFY(fresh.window->grab().save(m_out + QStringLiteral("/13-0-fresh-%1.png").arg(step + 1)));
            }
        }
        App app(true, &Pictures::makeSounds);
        app.window->findChild<QWidget *>(QStringLiteral("trouble"))->hide();
        const auto path = [&](const char *name) {
            return app.dir.filePath(QString::fromUtf8(name) + QStringLiteral(".wav"));
        };
        const auto shot = [&](const QString &name) {
            QCoreApplication::processEvents();
            QVERIFY(app.window->grab().save(m_out + QLatin1Char('/') + name + QStringLiteral(".png")));
        };
        const auto pick = [&](const QString &file) {
            app.grid()->setSelectedPath(file);
            Q_EMIT app.grid()->selectionChanged(file);
            QTest::qWait(700);
        };
        const QString monologue = path("Монолог Сизифа-Прайма (Смерть)");
        QTRY_VERIFY_WITH_TIMEOUT(!app.find<WaveCache>()->isBusy(), 25000);
        QTest::qWait(500);

        Sound *sound = app.library.find(monologue);
        sound->addCuePoint({QStringLiteral("I don't regret a second"), 15600});
        sound->setDefaultCue(0);
        sound->setGain(0.35f);
        pick(monologue);

        if (what == QLatin1String("sounds")) {
            shot("1-selected");
            app.player()->play(monologue, 20600);
            QTest::qWait(400);
            shot("1-playing");
            app.player()->stopAll();
            app.settings.setVolumesLinked(true);
            app.find<MasterVolume>()->findChild<Button *>()->click(); // for them and for oneself
            QEnterEvent enter({60, 40}, {60, 40}, {60, 40});
            QApplication::sendEvent(app.tile(path("Тарзан")), &enter);
            app.player()->playPrivately(path("Сирена корабельная"), 9000);
            QTest::qWait(400);
            shot("1-privately");
            app.player()->stopAll();
            app.find<SearchField>()->setText(QStringLiteral("vine"));
            QTest::qWait(300);
            shot("1-search");
        } else if (what == QLatin1String("places")) {
            app.window->openPlace(Place::Speech);
            QTest::qWait(350);
            shot("2-speech-empty");
            for (const char *phrase : {"привет", "я на минуту отойду, скоро вернусь", "gg wp"}) {
                Q_EMIT app.find<SpeechPage>()->findChild<QLineEdit *>()->setText(QString::fromUtf8(phrase));
                QTest::keyClick(app.find<SpeechPage>()->findChild<QLineEdit *>(), Qt::Key_Return);
                QTest::qWait(150);
            }
            shot("2-speech");
            app.player()->stopAll();

            // Two programs that sound, in this silent PipeWire of ours.
            QTemporaryDir elsewhere;
            const QString music = elsewhere.filePath(QStringLiteral("tune.wav"));
            writeWav(music, 16000, &Pictures::tune);
            QProcess programs[2];
            const char *names[2] = {"Firefox", "Discord"};
            for (int i = 0; i < 2; ++i) {
                programs[i].start(QStringLiteral("pw-play"),
                    {QStringLiteral("-P"), QStringLiteral("{ application.name = %1 application.process.binary = %2 }")
                         .arg(QLatin1String(names[i]), QString::fromLatin1(names[i]).toLower()), music});
            }
            app.window->openPlace(Place::Air);
            QTest::qWait(900);
            shot("2-air-off");
            for (QAbstractButton *b : app.window->findChildren<QAbstractButton *>()) {
                if (b->text() == QLatin1String("Firefox")) {
                    b->click();
                }
            }
            QTest::qWait(1500);
            shot("2-air");
            app.window->resize(1920, 1040);
            QTest::qWait(500);
            shot("2-air-screen");
            app.window->resize(430, 700);
            QTest::qWait(400);
            shot("2-air-narrow");
            app.window->resize(880, 700);
            for (QAbstractButton *b : app.window->findChildren<QAbstractButton *>()) {
                if (b->text() == QStringLiteral("×6")) {
                    b->click();
                    QTest::qWait(1600);
                    shot("2-air-overdrive");
                    b->click();
                    QTest::qWait(700);
                }
            }
            {
                // Vesktop shows the screen with the sound of the browser.
                QProcess copy;
                copy.start(QStringLiteral("pw-loopback"),
                    {QStringLiteral("--capture-props={ node.name = venmic-loopback-capture-1-2 node.autoconnect = false }"),
                     QStringLiteral("--playback-props={ node.name = venmic-loopback-playback-1-2 }")});
                QTest::qWait(500);
                const quint32 into = app.graph.findNode(QStringLiteral("venmic-loopback-capture-1-2"));
                const auto nodes = app.graph.nodes();
                for (auto it = nodes.begin(); it != nodes.end(); ++it) {
                    if (it->appName == QLatin1String("Firefox") && !app.graph.outputPorts(it.key()).isEmpty()) {
                        app.graph.link(app.graph.outputPorts(it.key()).first(), app.graph.inputPorts(into).first());
                    }
                }
                QTest::qWait(500);
                shot("2-air-shared");
                app.window->resize(430, 700);
                QTest::qWait(300);
                shot("2-air-shared-narrow");
                // The list grows with the programs, and the lamps give way to it.
                QProcess more[5];
                const char *others[5] = {"mpv", "Steam", "Telegram Desktop", "VLC", "Audacity"};
                for (int i = 0; i < 5; ++i) {
                    more[i].start(QStringLiteral("pw-play"), {QStringLiteral("-P"),
                        QStringLiteral("{ application.name = \"%1\" }").arg(QLatin1String(others[i])), music});
                    if (i == 1 || i == 4) {
                        for (const QSize &size : {QSize(880, 700), QSize(1920, 1040)}) {
                            app.window->resize(size);
                            QTest::qWait(700);
                            shot(QStringLiteral("2-air-many-%1-%2").arg(i + 3).arg(size.width()));
                        }
                    }
                }
                for (QProcess &one : more) {
                    FakeMicrophone::end(one);
                }
                app.window->resize(880, 700);
                FakeMicrophone::end(copy);
            }
            for (QProcess &p : programs) {
                p.terminate();
                p.waitForFinished(1000);
            }
            app.window->openPlace(Place::Settings);
            for (int i = 0; i < 5; ++i) {
                app.find<SettingsPage>()->openSection(i);
                QTest::qWait(400);
                shot(QStringLiteral("2-settings-%1").arg(i));
                if (i == 2) {
                    app.window->resize(880, 1080);
                    QTest::qWait(200);
                    shot("2-settings-2-whole");
                    app.window->resize(880, 700);
                }
            }
            app.find<SettingsPage>()->openSection(SettingsPage::Keys);
            QTest::qWait(200);
            for (QWidget *w : app.find<SettingsPage>()->findChildren<QWidget *>()) {
                if (w->accessibleName() == QLatin1String("Num 3") && w->isVisible()) {
                    App::press(w, {10, 10});
                    break;
                }
            }
            QTest::qWait(700);
            shot("2-key-asked");
            keys.say("LEARNED 73 0");
            QTest::qWait(260);
            shot("2-key-given");
            QTest::qWait(900);
            app.find<SettingsPage>()->openSection(SettingsPage::Looks);
            QTest::qWait(200);
            for (QWidget *w : app.find<SettingsPage>()->findChildren<QWidget *>()) {
                if (w->inherits("QAbstractButton") && w->width() == 64 && w->isVisible()
                    && (w->accessibleName() == QLatin1String("Lavender") || w->accessibleName() == QStringLiteral("Лаванда"))) {
                    App::press(w, {30, 30});
                    break;
                }
            }
            for (int frame = 0; frame < 5; ++frame) {
                shot(QStringLiteral("2-wave-%1").arg(frame));
                QTest::qWait(45);
            }
            QTest::qWait(700);
            Theme::set({});
            Theme::apply(*qApp);
            app.window->resize(1920, 1040);
            QTest::qWait(300);
            shot("2-settings-3-screen");
            app.window->resize(430, 700);
            QTest::qWait(300);
            shot("2-settings-3-narrow");
        } else if (what == QLatin1String("catalog")) {
            FakeSite site;
            app.window->openPlace(Place::Catalog);
            QTest::qWait(1200);
            for (QWidget *w : app.find<CatalogPage>()->findChildren<QWidget *>()) {
                if (w->accessibleName() == QLatin1String("Windows XP startup")) {
                    App::press(w, {80, 20});
                }
            }
            QTest::qWait(600);
            shot("6-catalog");
            site.status = 403;
            app.find<CatalogPage>()->search(QStringLiteral("vine boom"));
            QTest::qWait(600);
            shot("6-catalog-closed");
        } else if (what == QLatin1String("motion")) {
            // Frame by frame: a still shows that a thing has arrived, not that
            // it travelled.
            const auto film = [&](const char *name) {
                for (int frame = 0; frame < 6; ++frame) {
                    shot(QStringLiteral("7-%1-%2").arg(QLatin1String(name)).arg(frame));
                    QTest::qWait(30);
                }
                QTest::qWait(400);
            };
            app.tile(path("Тарзан"))->strike({30, 60});
            app.player()->play(path("Тарзан"));
            film("light");
            app.settings.setSingleSoundMode(false);
            app.tile(path("Тарзан"))->strikeKey();
            app.player()->play(path("Тарзан"));
            film("ripple");
            app.player()->stopAll();
            QTest::qWait(400);
            auto *side = app.find<Sidebar>();
            side->setCurrentCategory(QStringLiteral("music"));
            Q_EMIT side->categoryChanged(QStringLiteral("music"));
            film("category");
            app.window->openPlace(Place::Air);
            film("page");
            app.window->openPlace(Place::Sounds);
            side->setCurrentCategory(SoundLibrary::rootCategoryLabel());
            Q_EMIT side->categoryChanged(SoundLibrary::rootCategoryLabel());
            QTest::qWait(500);
            for (QWidget *w : side->findChildren<QWidget *>()) {
                if (w->accessibleName() == QLatin1String("phonk")) {
                    App::send(w, QEvent::MouseButtonPress, {60, 18}, Qt::LeftButton, Qt::LeftButton);
                    for (int step = 0; step < 6; ++step) {
                        const QPointF at(60, 18 - 14);
                        QMouseEvent move(QEvent::MouseMove, at, w->mapToGlobal(at), Qt::NoButton,
                                         Qt::LeftButton, Qt::NoModifier);
                        QApplication::sendEvent(w, &move);
                        shot(QStringLiteral("7-drag-%1").arg(step));
                        QTest::qWait(35);
                    }
                    break;
                }
            }
        } else if (what == QLatin1String("site")) {
            if (!qEnvironmentVariableIsSet("PIPECAST_ONLINE")) {
                QSKIP("asks the real site three times; set PIPECAST_ONLINE to allow it");
            }
            auto *page = app.find<CatalogPage>();
            app.window->openPlace(Place::Catalog);
            QTest::qWait(3000);
            shot("8-site-popular");
            page->search(QStringLiteral("кот"));
            QTest::qWait(3000);
            for (QWidget *w : page->findChildren<QWidget *>()) {
                if (w->isVisible() && w->height() == 54 && w->x() < 100 && w->y() < 20) {
                    App::press(w, {80, 20});
                    break;
                }
            }
            QTRY_VERIFY_WITH_TIMEOUT(app.player()->isPlaying(), 5000);
            QTest::qWait(400);
            shot("8-site-playing");
        } else if (what == QLatin1String("picker")) {
            // Covers of their own, and the card where another one is chosen. The finds
            // are plain colours, unless the real site may be asked.
            std::unique_ptr<FakePictures> site;
            if (qEnvironmentVariableIsSet("PIPECAST_ONLINE")) {
                qunsetenv("PIPECAST_PICTURE_SITE");
            } else {
                site = std::make_unique<FakePictures>();
            }
            int number = 0;
            for (const char *name : {"Vine boom", "Тарзан", "Trigger", "Монолог Сизифа-Прайма (Смерть)", "Всё на дно"}) {
                QImage cover(640, 360, QImage::Format_RGB32);
                QPainter painter(&cover);
                QLinearGradient ground(0, 0, 640, 360);
                ground.setColorAt(0, QColor::fromHsv(number * 67 % 360, 190, 210));
                ground.setColorAt(1, QColor::fromHsv((number * 67 + 60) % 360, 220, 60));
                painter.fillRect(cover.rect(), ground);
                painter.setBrush(QColor(255, 255, 255, 60));
                painter.setPen(Qt::NoPen);
                painter.drawEllipse(QPoint(420, 160), 130, 130);
                painter.end();
                addCover(path(name), cover);
                ++number;
            }
            app.library.rescan();
            QTRY_VERIFY(app.tile(path("Vine boom"))->hasImage());
            app.window->resize(1500, 900);
            pick(path("Vine boom"));
            QTest::qWait(500);
            shot("11-covers");
            Q_EMIT app.find<SoundPanel>()->pictureRequested();
            QTest::qWait(site ? 900 : 4500);
            shot("11-picker");
            app.find<PicturePicker>()->dismiss();
            // The first finds for a few more, as somebody would choose them.
            int which = 0;
            for (const char *name : {"Vine boom", "Bark fart", "Нет", "Эль Мачо!", "Chicken on tree screaming", "Fnaf 2 hallway"}) {
                auto *picker = app.find<PicturePicker>();
                picker->ask({path(name), QString::fromUtf8(name)});
                QTest::qWait(site ? 500 : 2600);
                const auto cells = picker->findChild<QScrollArea *>()->widget()->findChildren<QAbstractButton *>();
                if (cells.size() > which) {
                    cells.at(which)->click();
                }
                picker->dismiss();
                which = (which + 1) % 4;
            }
            app.player()->play(path("Bark fart"));
            QTest::qWait(700);
            shot("11-chosen");
            app.player()->stopAll();
            app.window->resize(430, 620);
            QTest::qWait(250);
            app.find<PicturePicker>()->ask({path("Тарзан"), QStringLiteral("Тарзан"), true, false, true});
            QTest::qWait(site ? 900 : 3500);
            shot("11-picker-narrow");
            app.find<PicturePicker>()->dismiss();
            app.grid()->setStyle(SoundGrid::Style::Rows);
            app.window->resize(1100, 760);
            QTest::qWait(600);
            shot("11-covers-rows");
        } else if (what == QLatin1String("looks")) {
            int number = 0;
            for (const Look &l : Theme::looks()) {
                Theme::set(QLatin1String(l.id));
                Theme::apply(*qApp);
                app.player()->play(monologue, 20600);
                QTest::qWait(350);
                shot(QStringLiteral("3-%1-%2").arg(++number).arg(QLatin1String(l.id)));
                app.player()->stopAll();
            }
            // The play of the light in a colour of one's own.
            for (const char *accent : {"#FF72B0", "#58B4FF", "#E8E9EE", "#7A1020"}) {
                Theme::set(QStringLiteral("lboard"));
                Theme::setAccent(QColor(QLatin1String(accent)));
                Theme::apply(*qApp);
                app.player()->play(monologue, 20600);
                QTest::qWait(350);
                shot(QStringLiteral("3-lboard-%1").arg(QLatin1String(accent + 1)));
                app.player()->stopAll();
            }
            Theme::setAccent({});
            Theme::set({});
            Theme::apply(*qApp);
        } else if (what == QLatin1String("overdrive")) {
            app.player()->play(monologue, 20600);
            QTest::qWait(400);
            for (QAbstractButton *b : app.window->findChildren<QAbstractButton *>()) {
                if (b->text() == QStringLiteral("×6")) {
                    b->click();
                }
            }
            for (int frame = 0; frame < 8; ++frame) {
                shot(QStringLiteral("9-blast-%1").arg(frame));
                QTest::qWait(25);
            }
            QTest::qWait(1300);
            shot("9-overdrive");
            app.window->resize(1920, 1040);
            QTest::qWait(300);
            shot("9-overdrive-screen");
            app.window->resize(430, 620);
            QTest::qWait(300);
            shot("9-overdrive-narrow");
        } else if (what == QLatin1String("update")) {
            FakeRelease release("n=$(cat \"$2/n\" 2>/dev/null || echo 0); echo $((n + 1)) > \"$2/n\"\n"
                                "echo ::build 46; sleep 1; echo ::password cmake ninja; sleep 1; echo ::install; sleep 1\n"
                                "[ $n = 0 ] && { echo ::missing Qt6Svg libpipewire-0.3; exit 1; }; exit 0\n");
            app.find<UpdateChecker>()->setEndpoint(QUrl(qEnvironmentVariable("PIPECAST_UPDATE_SITE") + QStringLiteral("/latest")));
            auto *updater = app.find<Updater>();
            updater->setProgram(release.program());
            app.window->openPlace(Place::Settings);
            app.find<SettingsPage>()->openSection(SettingsPage::Program);
            QTest::qWait(500);
            shot("12-0-rest");
            app.find<UpdateChecker>()->check();
            QTest::qWait(700);
            shot("12-1-found");
            for (int round = 0; round < 2; ++round) {
                app.window->resize(round ? 430 : 880, 700);
                updater->start(QStringLiteral("99.0.0"));
                QTest::qWait(850);
                shot(QStringLiteral("12-%1-building").arg(2 + round * 5));
                QTest::qWait(900);
                shot(QStringLiteral("12-%1-password").arg(3 + round * 5));
                QTest::qWait(900);
                shot(QStringLiteral("12-%1-installing").arg(4 + round * 5));
                QTRY_VERIFY(!updater->isBusy());
                QTest::qWait(300);
                shot(QStringLiteral("12-%1-%2").arg(5 + round * 5).arg(QLatin1String(round ? "done" : "failed")));
            }
            app.window->resize(880, 700);
            app.window->openPlace(Place::Sounds);
            app.window->sayUpdated();
            QTest::qWait(500);
            shot("12-91-updated");
        } else if (what == QLatin1String("welcome")) {
            app.settings.setHotkeyBindings({});
            putMicrophones({QString::fromUtf8("alsa_input.usb\tHyperX QuadCast"), QString::fromUtf8("alsa_input.pci\tВстроенный микрофон")});
            FakeMicrophone microphone;
            Q_EMIT app.find<SettingsPage>()->welcomeRequested();
            auto *page = app.find<Welcome>();
            QVERIFY(page);
            QTest::qWait(450);
            shot("13-1-look-run");
            QTest::qWait(1500);
            shot("13-1-look");
            page->go(Welcome::Microphone);
            QTest::qWait(400);
            shot("13-2-missing");
            microphone.plugIn();
            QTRY_COMPARE_WITH_TIMEOUT(app.mic.lastStatus(), VirtualMic::Status::NoPassthrough, 5000);
            QTest::qWait(600);
            shot("13-2-silent");
            const QString voice = app.dir.filePath(QStringLiteral("voice.wav"));
            writeWav(voice, 30000, speech(0.3, 1.4));
            microphone.speak(voice);
            QTRY_COMPARE_WITH_TIMEOUT(app.mic.lastStatus(), VirtualMic::Status::Ready, 5000);
            QTest::qWait(500);
            shot("13-2-ready-run");
            QTest::qWait(1900);
            shot("13-2-ready");
            microphone.listen(QStringLiteral("Discord"));
            QTRY_COMPARE_WITH_TIMEOUT(app.mic.listeners(), QStringList(QStringLiteral("Discord")), 5000);
            QTest::qWait(2000);
            shot("13-2-heard");
            page->go(Welcome::Keys);
            QTest::qWait(400);
            shot("13-3-choose");
            app.settings.setHotkeyBindings({{QStringLiteral("stop-all"), QStringLiteral("82")}});
            QTest::qWait(300);
            shot("13-3-press");
            keys.say("DOWN 82 0");
            QTest::qWait(130);
            shot("13-3-pressed");
            QTest::qWait(1500);
            shot("13-3-works");
            keys.client->disconnectFromServer();
            keys.server.close();
            QTest::qWait(900);
            shot("13-3-off");
            page->go(Welcome::Sounds);
            QTest::qWait(400);
            shot("13-4-sounds");
            app.window->openPlace(Place::Settings);
            app.find<SettingsPage>()->openSection(SettingsPage::Program);
            QTest::qWait(600);
            shot("13-5-program");
            Q_EMIT app.find<SettingsPage>()->welcomeRequested();
            page = nullptr;
            for (Welcome *one : app.window->findChildren<Welcome *>()) {
                page = one->isVisible() ? one : page;
            }
            QVERIFY(page);
            for (const QSize &size : {QSize(430, 700), QSize(430, 460), QSize(1920, 1040)}) {
                app.window->resize(size);
                for (int step = 0; step < 4; ++step) {
                    page->go(step);
                    QTest::qWait(500);
                    shot(QStringLiteral("13-%1x%2-%3").arg(size.width()).arg(size.height()).arg(step + 1));
                }
            }
        } else if (what == QLatin1String("screen")) {
            // As wide as a screen, which is how it is mostly used.
            app.window->resize(1920, 1040);
            QTest::qWait(400);
            shot("10-screen-tiles");
            app.settings.setSingleSoundMode(false);
            app.player()->play(path("Тарзан"));
            app.player()->play(path("Сирена корабельная"), 9000);
            for (int i = 0; i < 3; ++i) {
                app.player()->play(monologue, 20600 + i * 2500);
            }
            QTest::qWait(400);
            shot("10-screen-many");
            app.grid()->setStyle(SoundGrid::Style::Rows);
            QTest::qWait(500);
            shot("10-screen-rows");
            app.player()->stopAll();
            app.grid()->setStyle(SoundGrid::Style::Tiles);
            writeWav(path("Песенка"), 7000, &Pictures::tune);
            app.library.rescan();
            app.player()->play(path("Песенка"), 1500);
            QTest::qWait(1100);
            shot("10-screen-music");
            app.player()->stopAll();
            app.grid()->setStyle(SoundGrid::Style::Rows);
            app.window->resize(1280, 800);
            QTest::qWait(400);
            shot("10-laptop-rows");
            app.grid()->setStyle(SoundGrid::Style::Tiles);
            QTest::qWait(500);
            shot("10-laptop-tiles");
        } else if (what == QLatin1String("shapes")) {
            app.grid()->setStyle(SoundGrid::Style::Rows);
            app.player()->play(path("Сирена корабельная"), 9000);
            QTest::qWait(400);
            QEnterEvent over({60, 20}, {60, 20}, {60, 20});
            QApplication::sendEvent(app.tile(path("Тарзан")), &over);
            QTest::qWait(250);
            shot("4-rows");
            app.player()->stopAll();
            app.grid()->setStyle(SoundGrid::Style::Tiles);
            app.window->resize(430, 620);
            QTest::qWait(300);
            shot("4-narrow");
            app.window->resize(1400, 860);
            QTest::qWait(300);
            shot("4-wide");
        } else {
            const auto menu = [&](const QString &name, const std::function<void()> &open) {
                QTimer::singleShot(200, qApp, [&] {
                    QWidget *popup = QApplication::activePopupWidget();
                    QVERIFY(popup);
                    QVERIFY(popup->grab().save(m_out + QLatin1Char('/') + name + QStringLiteral(".png")));
                    popup->close();
                });
                open();
            };
            menu(QStringLiteral("5-menu-category"), [&] {
                for (QWidget *w : app.find<Sidebar>()->findChildren<QWidget *>()) {
                    if (w->accessibleName() == QLatin1String("music")) {
                        App::press(w, {18, 18});
                        return;
                    }
                }
            });
            menu(QStringLiteral("5-menu-sound"), [&] {
                App::press(app.tile(path("Тарзан")), {40, 40}, Qt::RightButton);
            });
            pick(monologue);
            menu(QStringLiteral("5-menu-mark"), [&] {
                Timeline *line = app.timeline();
                App::press(line, {int(line->width() * 15.6 / 29) + 4, line->height() - 8}, Qt::RightButton);
            });
            app.window->openPlace(Place::Settings);
            app.find<SettingsPage>()->openSection(SettingsPage::Program);
            QTest::qWait(300);
            {
                Choice *language = nullptr;
                for (Choice *c : app.find<SettingsPage>()->findChildren<Choice *>()) {
                    language = c->findText(QStringLiteral("English")) >= 0 ? c : language;
                }
                QVERIFY(language);
                language->showPopup();
                language->view()->setCurrentIndex(language->model()->index(1, 0));
                QTest::qWait(150);
                QVERIFY(language->view()->window()->grab().save(m_out + QStringLiteral("/5-list.png")));
                language->hidePopup();
            }
            app.find<SettingsPage>()->openSection(SettingsPage::Looks);
            QTest::qWait(300);
            menu(QStringLiteral("5-colour"), [&] {
                for (QAbstractButton *b : app.find<ColourRow>()->findChildren<QAbstractButton *>()) {
                    if (b == app.find<ColourRow>()->findChildren<QAbstractButton *>().last()) {
                        b->click();
                    }
                }
            });
            app.window->openPlace(Place::Sounds);
            QTimer::singleShot(250, qApp, [&] {
                QWidget *box = QApplication::activeModalWidget();
                QVERIFY(box);
                QVERIFY(box->grab().save(m_out + QStringLiteral("/5-question.png")));
                box->close();
            });
            QMessageBox::question(app.window.get(), QStringLiteral("Pipecast"),
                                  QCoreApplication::translate("sp::SettingsPage",
                "Install the services of the virtual microphone again?\n\n"
                "The sound will not be interrupted: PipeWire is not restarted."));
            app.find<Toast>()->say(app.window->tr("\"%1\" is in the trash").arg(QStringLiteral("Тарзан")),
                                   app.window->tr("Undo"), [] {});
            QTest::qWait(400);
            shot("5-toast");
        }
    }
};

QTEST_MAIN(Pictures)
#include "pictures.moc"
