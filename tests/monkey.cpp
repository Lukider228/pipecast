// Somebody who presses everything, everywhere, in no order at all.
//
// A crash, an error found by the sanitizer or a broken promise from check()
// ends it. The same seed makes the same presses, so what was found can be found
// again:
//
//   MONKEY_SEED=7 MONKEY_SECONDS=60 tests/with-private-pipewire.sh build/test-monkey

#include "support.h"
#include "ui/SettingsPage.h"

#include "audio/WaveCache.h"
#include "input/KeyNames.h"
#include "ui/CatalogPage.h"
#include "ui/Controls.h"
#include "ui/PlayerBar.h"
#include "ui/SoundPanel.h"
#include "ui/Overdrive.h"
#include "ui/SearchField.h"
#include "ui/Sidebar.h"
#include "ui/Welcome.h"

#include <QAbstractSpinBox>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QRandomGenerator>
#include <QScrollBar>
#include <QWheelEvent>

#include <cstdio>

#include <sanitizer/common_interface_defs.h>

using namespace sp;

/// Whatever the program wants opened outside goes here: the monkey must not
/// open windows on the desk of whoever has let it loose.
class Nowhere : public QObject {
    Q_OBJECT
public Q_SLOTS:
    void open(const QUrl &) {}
};

class Monkey : public QObject {
    Q_OBJECT

    static inline QSet<QString> s_warnings;
    static void note(QtMsgType type, const QMessageLogContext &, const QString &text)
    {
        if (type != QtDebugMsg && type != QtInfoMsg) {
            if (!s_warnings.contains(text) && !text.startsWith(QLatin1String("This plugin"))
                && !text.contains(QLatin1String("systemTrayWindowChanged"))) {
                std::fprintf(stderr, "said by Qt: %s\n", qPrintable(text));
                __sanitizer_print_stack_trace(); // who has made it say that
            }
            s_warnings.insert(text);
        }
        if (type == QtFatalMsg) {
            abort();
        }
    }

    QRandomGenerator m_dice;
    QStringList      m_deeds; ///< the last things done, for the report

    int dice(int below) { return below > 0 ? int(m_dice.bounded(below)) : 0; }
    template <typename T> T oneOf(const QList<T> &list) { return list.at(dice(int(list.size()))); }
    void did(const QString &what)
    {
        m_deeds << what;
        while (m_deeds.size() > 25) {
            m_deeds.removeFirst();
        }
    }

    /// Buttons that lead out of the program: to the network, to the services.
    static bool isOutOfBounds(QWidget *widget)
    {
        static const QStringList names = {"Check for updates", "Checking…", "Repair",
                                          "Switch over", "Set it up", "Once more", "Switch on"};
        auto *button = qobject_cast<QAbstractButton *>(widget);
        return button && names.contains(button->text());
    }

    QWidget *somethingVisible(QWidget *window)
    {
        QList<QWidget *> all;
        for (QWidget *w : window->findChildren<QWidget *>()) {
            if (w->isVisible() && w->width() > 0 && w->height() > 0 && !isOutOfBounds(w)) {
                all << w;
            }
        }
        return all.isEmpty() ? window : oneOf(all);
    }
    QPoint somewhereIn(const QWidget *w)
    {
        return {dice(std::max(1, w->width())), dice(std::max(1, w->height()))};
    }

    /// Menus and dialogs run loops of their own; this gets the monkey out.
    void leavePopups()
    {
        if (auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget())) {
            const QList<QAction *> actions = menu->actions();
            if (!actions.isEmpty() && dice(3) > 0) {
                QAction *action = oneOf(actions);
                did(QStringLiteral("menu: ") + action->text());
                if (action->isEnabled() && !action->menu() && !action->isSeparator()) {
                    // Posted, to be delivered once this is over: what the item
                    // opens has a loop of its own, and would be waiting for
                    // the very timer it was opened from.
                    const QPoint at = menu->actionGeometry(action).center();
                    for (const auto type : {QEvent::MouseMove, QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
                        QCoreApplication::postEvent(menu, new QMouseEvent(type, QPointF(at),
                            QPointF(menu->mapToGlobal(at)), type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                            type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier));
                    }
                    return;
                }
            }
            for (QWidget *w : menu->findChildren<QWidget *>()) {
                if (auto *slider = qobject_cast<Slider *>(w)) {
                    slider->setValue(dice(201));
                } else if (auto *field = qobject_cast<QLineEdit *>(w)) {
                    QTest::keyClicks(field, QStringLiteral("xy"));
                }
            }
            menu->close();
        } else if (QWidget *popup = QApplication::activePopupWidget()) {
            popup->close();
        } else if (QWidget *dialog = QApplication::activeModalWidget()) {
            did(QStringLiteral("dialog closed: ") + dialog->windowTitle());
            dialog->close();
        }
    }

    void act(App &app, FakeKeyService &keys, FakeSite &site, FakeMicrophone &microphone)
    {
        MainWindow *window = app.window.get();
        const auto files = [&] {
            QStringList all;
            for (const Sound &s : app.library.sounds()) {
                all << s.path();
            }
            return all;
        };
        // While the first steps are there they get their share of it.
        if (auto *page = app.find<Welcome>(); page && page->isVisible() && dice(3) == 0) {
            if (dice(4) == 0) {
                const int step = dice(6) - 1;
                did(QStringLiteral("first steps, %1").arg(step));
                page->go(step);
            } else {
                QWidget *w = somethingVisible(page);
                did(QStringLiteral("first steps, press %1 %2").arg(QLatin1String(w->metaObject()->className()), w->accessibleName()));
                App::press(w, somewhereIn(w));
            }
            return;
        }
        switch (dice(31)) {
        case 0: case 1: case 2: case 3: {
            QWidget *w = somethingVisible(window);
            const QPoint at = somewhereIn(w);
            did(QStringLiteral("press %1 %2").arg(QLatin1String(w->metaObject()->className()), w->accessibleName()));
            App::press(w, at, dice(6) == 0 ? Qt::RightButton : Qt::LeftButton);
            break;
        }
        case 4: case 5: {
            const QStringList order = app.grid()->order();
            if (!order.isEmpty()) {
                SoundTile *tile = app.tile(oneOf(order));
                const int how = dice(4);
                did(QStringLiteral("tile %1, way %2").arg(QFileInfo(tile->path()).fileName()).arg(how));
                if (how == 0) {
                    App::doublePress(tile, somewhereIn(tile));
                } else if (how == 1) {
                    App::press(tile, somewhereIn(tile), Qt::RightButton);
                } else {
                    App::press(tile, somewhereIn(tile));
                }
            }
            break;
        }
        case 6: case 7: { // carry something somewhere
            QWidget *w = dice(2) ? static_cast<QWidget *>(app.grid()->order().isEmpty()
                                       ? nullptr : app.tile(oneOf(app.grid()->order())))
                                 : somethingVisible(app.find<Sidebar>());
            if (w && w->isVisible()) {
                const QPoint to = dice(2) ? somethingVisible(app.find<Sidebar>())->mapToGlobal(QPoint(40, 12))
                                          : window->mapToGlobal(somewhereIn(window));
                did(QStringLiteral("drag %1 %2").arg(QLatin1String(w->metaObject()->className()), w->accessibleName()));
                App::drag(w, somewhereIn(w), to);
            }
            break;
        }
        case 8: case 9: case 10: {
            static const QList<int> some = {Qt::Key_Up, Qt::Key_Down, Qt::Key_Left, Qt::Key_Right,
                Qt::Key_Return, Qt::Key_Space, Qt::Key_Escape, Qt::Key_F2, Qt::Key_Delete,
                Qt::Key_Backspace, Qt::Key_Tab, Qt::Key_V, Qt::Key_O, Qt::Key_1};
            QWidget *to = QApplication::focusWidget() ? QApplication::focusWidget() : window;
            const int key = oneOf(some);
            did(QStringLiteral("key %1 to %2").arg(key, 0, 16).arg(QLatin1String(to->metaObject()->className())));
            QTest::keyClick(to, Qt::Key(key), dice(12) == 0 ? Qt::ControlModifier : Qt::NoModifier);
            break;
        }
        case 11:
            did(QStringLiteral("resize"));
            window->resize(430 + dice(1500), 460 + dice(560));
            break;
        case 12: {
            const Place place = Place(dice(5));
            did(QStringLiteral("place %1").arg(int(place)));
            window->openPlace(place);
            break;
        }
        case 13: {
            const QList<Look> &looks = Theme::looks();
            const Look &look = looks.at(dice(int(looks.size())));
            did(QStringLiteral("theme %1").arg(QLatin1String(look.id)));
            Theme::set(QLatin1String(look.id));
            Theme::apply(*qApp);
            app.grid()->setStyle(dice(2) ? SoundGrid::Style::Tiles : SoundGrid::Style::Rows);
            break;
        }
        case 14: { // the folder changes behind the program's back
            const int how = dice(6);
            const QStringList all = files();
            did(QStringLiteral("disk, way %1").arg(how));
            if (how == 0 || all.size() < 6) {
                writeWav(app.dir.filePath(QStringLiteral("%1new%2.wav").arg(dice(2) ? "Memes/" : "")
                                              .arg(dice(40))), 200 + dice(1500), {}, 8000);
            } else if (how == 1) {
                QFile::remove(oneOf(all));
            } else if (how == 2) {
                const QString one = oneOf(all);
                QFile::rename(one, one + QStringLiteral(".wav"));
            } else if (how == 3) {
                QDir(app.dir.path()).mkdir(QStringLiteral("Folder %1").arg(dice(6)));
            } else if (how == 4) {
                QDir(app.dir.filePath(QStringLiteral("Folder %1").arg(dice(6)))).removeRecursively();
            } else {
                QFile broken(app.dir.filePath(QStringLiteral("broken%1.mp3").arg(dice(5))));
                if (broken.open(QIODevice::WriteOnly)) {
                    broken.write(QByteArray(dice(3000), char(dice(256))));
                }
            }
            if (dice(2)) {
                app.library.rescan();
            }
            break;
        }
        case 15: case 16: { // somebody is playing a game and using the keys
            if (!keys.client || keys.client->state() != QLocalSocket::ConnectedState) {
                break;
            }
            const int how = dice(10);
            const int code = QList<int>{71, 72, 75, 76, 77, 82, 83, 1}.at(dice(8));
            did(QStringLiteral("key service, way %1, code %2").arg(how).arg(code));
            if (how == 0) {
                keys.say("TIMEOUT");
            } else if (how < 3) {
                keys.say(qPrintable(QStringLiteral("LEARNED %1 0 1").arg(code)));
            } else if (how == 3) {
                keys.client->disconnectFromServer();
            } else {
                keys.say(qPrintable(QStringLiteral("DOWN %1 0 %2").arg(code).arg(dice(2))));
            }
            break;
        }
        case 17: {
            QWidget *w = somethingVisible(window);
            const QPoint at = somewhereIn(w);
            did(QStringLiteral("wheel on %1").arg(QLatin1String(w->metaObject()->className())));
            QWheelEvent wheel(at, w->mapToGlobal(at), {}, {0, dice(2) ? 120 : -120}, Qt::NoButton,
                              dice(2) ? Qt::ControlModifier : Qt::NoModifier, Qt::NoScrollPhase, false);
            QApplication::sendEvent(w, &wheel);
            break;
        }
        case 18: {
            const QList<Slider *> sliders = window->findChildren<Slider *>();
            Slider *slider = oneOf(sliders);
            did(QStringLiteral("slider ") + slider->accessibleName());
            slider->setValue(dice(201));
            break;
        }
        case 19:
            did(QStringLiteral("site"));
            site.status = QList<int>{200, 200, 200, 403, 500}.at(dice(5));
            site.newLayout = dice(6) == 0;
            site.soundDelayMs = dice(3) == 0 ? 60 : 0;
            break;
        case 20:
            did(QStringLiteral("microphone"));
            app.engine.setMicOutputEnabled(dice(3) > 0);
            break;
        case 21: {
            did(QStringLiteral("type"));
            auto *field = app.find<SearchField>();
            field->setText(QStringList{"o", "ne", "", "щ", "%1", "(", "new"}.at(dice(7)));
            break;
        }
        case 22:
            did(QStringLiteral("modes"));
            app.settings.setSingleSoundMode(dice(2));
            app.player()->setLoop(dice(2));
            app.settings.setLevelNewSounds(dice(2));
            break;
        case 23: { // straight at the timeline: marks, scrubbing
            Timeline *line = app.timeline();
            did(QStringLiteral("timeline"));
            if (dice(3) == 0) {
                App::drag(line, somewhereIn(line), line->mapToGlobal(somewhereIn(line)));
            } else {
                App::press(line, somewhereIn(line), dice(4) == 0 ? Qt::RightButton : Qt::LeftButton);
            }
            break;
        }
        case 25:
            did(QStringLiteral("overdrive"));
            for (QAbstractButton *b : app.find<PlayerBar>()->findChildren<QAbstractButton *>()) {
                if (b->text() == QStringLiteral("×6")) {
                    b->click();
                }
            }
            break;
        case 26: {
            did(QStringLiteral("a section of the settings"));
            window->openPlace(Place::Settings);
            app.find<SettingsPage>()->openSection(dice(5));
            break;
        }
        case 27: { // the same sound over and over, and phrases among them
            did(QStringLiteral("hammer"));
            const QStringList all = files();
            const int times = 1 + dice(40);
            for (int i = 0; i < times && !all.isEmpty(); ++i) {
                app.player()->play(all.at(dice(3) % all.size()));
            }
            break;
        }
        case 28:
            did(QStringLiteral("the first steps"));
            Q_EMIT app.find<SettingsPage>()->welcomeRequested();
            app.find<Welcome>()->go(dice(4));
            break;
        case 29: { // the services of the microphone come and go
            QProcess *all[] = {&microphone.device, &microphone.voice, &microphone.listener};
            const int which = dice(3);
            did(QStringLiteral("microphone service %1").arg(which));
            if (all[which]->state() != QProcess::NotRunning) {
                FakeMicrophone::end(*all[which]);
            } else if (which == 0) {
                microphone.plugIn();
            } else if (which == 1) {
                microphone.speak(app.file("one 0.wav"));
            } else {
                microphone.listen(dice(2) ? QStringLiteral("Discord") : QStringLiteral("WEBRTC VoiceEngine"));
            }
            break;
        }
        case 24:
            did(QStringLiteral("hide and show"));
            window->hide();
            QTest::qWait(dice(30));
            window->reveal();
            break;
        default:
            did(QStringLiteral("wait"));
            QTest::qWait(dice(120));
        }
    }

    /// What has to be true whatever has been pressed.
    QString check(App &app)
    {
        // A look is given the time to be seen before the next one takes its place.
        // First of all, because anything may happen while we wait.
        for (int i = 0; i < 40 && Theme::nuclear() != app.player()->boost(); ++i) {
            QTest::qWait(10);
        }
        const QStringList order = app.grid()->order();
        if (QSet<QString>(order.begin(), order.end()).size() != order.size()) {
            return QStringLiteral("a sound is shown twice");
        }
        const bool six = app.player()->boost();
        if (Theme::nuclear() != six || app.find<HazardTape>()->isVisibleTo(app.window.get()) != six) {
            return QStringLiteral("the window does not say whether the overdrive is on");
        }
        const auto &voices = app.player()->voices();
        const bool heard = std::any_of(voices.begin(), voices.end(), [](const Player::Voice &v) { return !v.paused; });
        for (QWidget *w : app.window->centralWidget()->findChildren<QWidget *>(Qt::FindDirectChildrenOnly)) {
            if (dynamic_cast<Glow *>(w) && w->isVisible() && !(six && heard)) {
                return QStringLiteral("the edges burn with nothing to burn for");
            }
        }
        if (voices.size() >= kMaxVoices) {
            return QStringLiteral("more is sounding than the engine has places for");
        }
        if (app.find<SoundPanel>()->isVisible() && app.find<PlayerBar>()->showsVolume()) {
            return QStringLiteral("two volumes of one sound");
        }
        // The one above the tiles; the card where a picture is chosen has another.
        if (app.grid()->parentWidget()->findChild<SearchField *>()->text().trimmed().isEmpty()) {
            const QString open = app.find<Sidebar>()->currentCategory();
            QStringList expected;
            for (const Sound &s : app.library.sounds()) {
                const QString own = s.category().isEmpty() ? SoundLibrary::rootCategoryLabel() : s.category();
                if (open.isNull() || own == open) {
                    expected << s.path();
                }
            }
            if (order != expected) {
                const auto names = [](const QStringList &paths) {
                    QStringList all;
                    for (const QString &path : paths) {
                        all << QFileInfo(path).fileName();
                    }
                    return all.join(QStringLiteral(", "));
                };
                return QStringLiteral("the tiles are not the sounds of \"%1\": \"%2\" against \"%3\"")
                    .arg(open, names(order), names(expected));
            }
        }
        const PlayerBar::Shown shown = app.find<PlayerBar>()->shown();
        if (shown.source == PlayerBar::Source::Library) {
            const Sound *sound = app.library.find(app.grid()->selectedPath());
            if (!sound || sound->title() != shown.name) {
                return QStringLiteral("the bar shows \"%1\", selected is \"%2\"")
                    .arg(shown.name, app.grid()->selectedPath());
            }
        }
        for (const Player::Voice &voice : app.player()->voices()) {
            const bool ours = voice.kind == Player::Kind::Sound || voice.kind == Player::Kind::Private;
            if (ours && voice.positionMs < 0) {
                return QStringLiteral("a sound at a negative position");
            }
        }
        QHash<QString, QString> seen;
        const QHash<QString, QString> bindings = app.settings.hotkeyBindings();
        for (auto it = bindings.begin(); it != bindings.end(); ++it) {
            if (seen.contains(it.value())) {
                return QStringLiteral("one key for two things: ") + it.value();
            }
            seen.insert(it.value(), it.key());
        }
        return {};
    }

private Q_SLOTS:
    void loose()
    {
        NEEDS_SOUND;
        const uint seed = qEnvironmentVariableIsSet("MONKEY_SEED")
            ? qEnvironmentVariableIntValue("MONKEY_SEED") : 1;
        const int seconds = qEnvironmentVariableIsSet("MONKEY_SECONDS")
            ? qEnvironmentVariableIntValue("MONKEY_SECONDS") : 10;
        m_dice.seed(seed);
        Nowhere nowhere;
        for (const char *scheme : {"http", "https", "file"}) {
            QDesktopServices::setUrlHandler(QLatin1String(scheme), &nowhere, "open");
        }
        const QtMessageHandler before = qInstallMessageHandler(&Monkey::note);

        FakeKeyService keys;
        FakeSite site;
        FakeMicrophone microphone;
        putMicrophones({QStringLiteral("alsa.usb\tHeadset"), QStringLiteral("alsa.pci\tBuilt in")});
        {
            App app(true, [](App &a) {
                for (const char *c : {"Memes", "Music"}) {
                    QDir(a.dir.path()).mkdir(QLatin1String(c));
                }
                for (int i = 0; i < 14; ++i) {
                    writeWav(a.dir.filePath(QStringLiteral("%1one %2.wav")
                                 .arg(QStringList{"", "Memes/", "Music/"}.at(i % 3))
                                 .arg(i)), 150 + i * 220, tone(200 + i * 90, 0.1 + i * 0.05), 8000);
                }
                const QString p = QLatin1String(kSoundActionPrefix);
                a.settings.setHotkeyBindings({{"stop-all", "82"}, {"pause-resume", "83"},
                                              {p + a.file("one 0.wav"), "71"}, {p + a.file("one 3.wav"), "72"}});
            });
            QTimer popups;
            connect(&popups, &QTimer::timeout, this, [this] { leavePopups(); });
            popups.start(12);

            QElapsedTimer clock;
            clock.start();
            int deeds = 0;
            for (; clock.elapsed() < seconds * 1000; ++deeds) {
                act(app, keys, site, microphone);
                if (dice(3) == 0) {
                    QTest::qWait(dice(25));
                } else {
                    QCoreApplication::processEvents();
                }
                const QString wrong = check(app);
                QVERIFY2(wrong.isEmpty(), qPrintable(QStringLiteral("seed %1, deed %2: %3\n  %4")
                             .arg(seed).arg(deeds).arg(wrong, m_deeds.join(QStringLiteral("\n  ")))));
            }

            // And after all of it the program still falls quiet and goes to sleep.
            leavePopups();
            app.player()->setLoop(false);
            app.player()->stopAll();
            QTRY_VERIFY_WITH_TIMEOUT(!app.engine.isPlaying(), 3000);
            QTRY_VERIFY_WITH_TIMEOUT(!app.player()->isAwake(), 3000);
            // Not qInfo(): under a desktop that goes to the system journal.
            std::printf("seed %u: %d deeds in %d s\n", seed, deeds, seconds);
        }
        qInstallMessageHandler(before);
        for (const QString &warning : std::as_const(s_warnings)) {
            std::printf("said by Qt: %s\n", qPrintable(warning.left(200)));
        }
    }
};

QTEST_MAIN(Monkey)
#include "monkey.moc"
