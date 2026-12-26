// What one does to the window and what comes of it. No sound needed: a sound
// counts as started once the player has it.

#include "support.h"

#include "audio/WaveCache.h"
#include "audio/BroadcastRouter.h"
#include "audio/Speech.h"
#include "core/Autostart.h"
#include "core/Support.h"
#include "input/HotkeyClient.h"
#include "input/KeyNames.h"
#include "net/Updater.h"
#include "ui/AirPage.h"
#include "ui/CatalogPage.h"
#include "ui/ColourPicker.h"
#include "ui/Controls.h"
#include "ui/Effects.h"
#include "ui/Equalizer.h"
#include "ui/Frames.h"
#include "ui/KeyPrompt.h"
#include "ui/MasterVolume.h"
#include "ui/Overdrive.h"
#include "ui/PageStack.h"
#include "ui/PicturePicker.h"
#include "ui/PlayerBar.h"
#include "ui/SearchField.h"
#include "ui/SettingsPage.h"
#include "ui/SoundPanel.h"
#include "ui/SpeechPage.h"
#include "ui/ThemeRow.h"
#include "ui/TrayIcon.h"
#include "ui/Welcome.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QAbstractItemView>
#include <QDesktopServices>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QScopeGuard>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>
#include <QSpinBox>
#include <QVariantAnimation>
#include <QWheelEvent>

#include <vector>

using namespace sp;

/// Stands in for what Plasma puts into every program: it looks where the
/// colours of the title bar lie when the palette changes, and only then.
struct Desktop : QObject {
    QString shown = qApp->property("KDE_COLOR_SCHEME_PATH").toString();
    Desktop() { qApp->installEventFilter(this); }
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == qApp && event->type() == QEvent::ApplicationPaletteChange) {
            shown = qApp->property("KDE_COLOR_SCHEME_PATH").toString();
        }
        return false;
    }
};

/// What is on the screen where this widget is, painted piece by piece as it has
/// been. A picture taken of a widget paints all of it anew: it shows what ought to be
/// there, and makes it so.
static QImage onScreen(const App &app, const QWidget *widget)
{
    const QRect where(widget->mapTo(app.window.get(), QPoint(0, 0)), widget->size());
    return app.window->screen()->grabWindow(app.window->winId(), where.x(), where.y(), where.width(), where.height()).toImage();
}

/// Where links go that would be opened outside.
class Opened : public QObject {
    Q_OBJECT
public:
    QList<QUrl> urls;
public Q_SLOTS:
    void open(const QUrl &url) { urls << url; }
};

class Window : public QObject {
    Q_OBJECT

    static QWidget *categoryRow(const App &app, const QString &name)
    {
        for (QWidget *w : app.find<Sidebar>()->findChildren<QWidget *>()) {
            if (w->accessibleName() == name && w->isVisible()) {
                return w;
            }
        }
        return nullptr;
    }
    static QAbstractButton *button(QWidget *in, const QString &tip)
    {
        for (QAbstractButton *b : in->findChildren<QAbstractButton *>()) {
            if (b->toolTip().startsWith(tip)) {
                return b;
            }
        }
        return nullptr;
    }

private Q_SLOTS:
    void initTestCase() { QStandardPaths::setTestModeEnabled(!haveSound()); }

    /// The timeline kept a pointer into a list that a rescan throws away.
    void timelineSurvivesNewFiles()
    {
        App app;
        App::press(app.tile(app.file("short.wav")), {40, 40});
        for (int i = 0; i < 60; ++i) {
            writeWav(app.dir.filePath(QStringLiteral("a%1.wav").arg(i)), 10);
        }
        app.library.rescan();
        QPixmap picture(app.timeline()->size());
        app.timeline()->render(&picture);
        QTRY_COMPARE(app.timeline()->durationMs(), 300);
    }

    /// Where the playhead is to be seen: above the wave there is nothing else. −1: nowhere.
    static int headOnScreen(const App &app)
    {
        const QImage strip = onScreen(app, app.timeline());
        int best = 0;
        for (int x = 1; x < strip.width(); ++x) {
            best = qGray(strip.pixel(x, 3)) > qGray(strip.pixel(best, 3)) ? x : best;
        }
        return qGray(strip.pixel(best, 3)) > 150 ? best : -1;
    }

    /// How many points of the timeline are not what they ought to be. The edge of a line
    /// may be a fifth of a point late.
    static int wrongOnScreen(const App &app)
    {
        const QImage there = onScreen(app, app.timeline());
        const QImage wanted = app.timeline()->grab().toImage();
        int wrong = 0;
        for (int y = 0; y < there.height(); ++y) {
            for (int x = 0; x < there.width(); ++x) {
                wrong += std::abs(qGray(there.pixel(x, y)) - qGray(wanted.pixel(x, y))) > 60;
            }
        }
        return wrong;
    }

    /// A minute of sound on the timeline, the playhead lit and at the beginning.
    static void showAMinute(App &app)
    {
        writeWav(app.file("song.wav"), 60000, {}, 8000);
        app.library.rescan();
        app.grid()->setSelectedPath(app.file("song.wav"));
        Q_EMIT app.grid()->selectionChanged(app.file("song.wav"));
        QTRY_COMPARE(app.timeline()->durationMs(), 60000);
        QTRY_VERIFY(!app.find<WaveCache>()->isBusy()); // it would say that nothing plays
        QTest::qWait(400);
        app.timeline()->setPosition(0);
        QTRY_COMPARE(headOnScreen(app), 0);
        QTest::qWait(300); // it has lit up altogether, and the wave has grown
    }

    /// On a monitor of a hundred frames a minute of sound moves by a seventh of a point
    /// from one to the next. No step was ever worth drawing, and the playhead stood still
    /// until the mouse came.
    void playheadMovesHoweverLongTheSound()
    {
        App app;
        showAMinute(app);
        Timeline *line = app.timeline();
        for (int ms = 0; ms <= 5000; ms += 10) {
            line->setPosition(ms);
            QCoreApplication::processEvents();
            if (ms % 500 == 0) {
                const double wanted = double(ms) / 60000 * line->width();
                QVERIFY2(std::abs(headOnScreen(app) - wanted) < 2,
                         qPrintable(QStringLiteral("at %1 ms it stands at %2 and not at %3")
                                        .arg(ms).arg(headOnScreen(app)).arg(wanted)));
            }
        }
        QCOMPARE(wrongOnScreen(app), 0);
    }

    /// Now and then a frame is late, and its step is long enough. It was drawn from the
    /// step before it and not from where the line still stood, and that line stayed on
    /// the wave for good: a whole fence of them after a minute.
    void playheadLeavesNoTrace()
    {
        App app;
        showAMinute(app);
        for (int frame = 1, ms = 0; ms < 6000; ++frame) {
            ms += frame % 50 ? 10 : 40;
            app.timeline()->setPosition(ms);
            QCoreApplication::processEvents();
        }
        QCOMPARE(wrongOnScreen(app), 0);
    }

    void timelineLetsGoOfADeletedFile()
    {
        App app;
        App::press(app.tile(app.file("short.wav")), {40, 40});
        QTRY_COMPARE(app.timeline()->durationMs(), 300);
        QFile::remove(app.file("short.wav"));
        app.library.rescan();
        QCOMPARE(app.timeline()->durationMs(), 0);
        QVERIFY(app.grid()->selectedPath().isEmpty());
    }

    /// Of the three ways to move a file, only renaming the sound did this.
    void keyFollowsTheFile_data()
    {
        QTest::addColumn<QString>("how");
        QTest::addColumn<QString>("where");
        QTest::newRow("sound renamed")      << "rename"   << "Memes/two.wav";
        QTest::newRow("moved to a category") << "move"    << "one.wav";
        QTest::newRow("category renamed")   << "category" << "Jokes/one.wav";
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

    // --- the sounds --------------------------------------------------------

    void onePressShowsAndTwoPlay()
    {
        App app;
        SoundTile *tile = app.tile(app.file("short.wav"));
        App::press(tile, {40, 40});
        QCOMPARE(app.grid()->selectedPath(), app.file("short.wav"));
        QTRY_COMPARE(app.timeline()->durationMs(), 300);
        QVERIFY(!app.player()->isPlaying());
        App::doublePress(tile, {40, 40});
        QVERIFY(app.player()->isPlaying());
        QCOMPARE(app.player()->latest()->path, app.file("short.wav"));
        QVERIFY(app.player()->latest()->isHeardByOthers());
    }

    void listeningIsForOneselfOnly()
    {
        App app;
        SoundTile *tile = app.tile(app.file("short.wav"));
        App::press(tile, tile->toolCentre(SoundTile::Tool::Listen));
        QVERIFY(app.player()->isPlaying());
        QVERIFY(!app.player()->latest()->isHeardByOthers());
        QCOMPARE(tile->playing(), SoundTile::Playing::ForMe);
        App::press(tile, tile->toolCentre(SoundTile::Tool::Listen)); // the same button stops it
        QVERIFY(!app.player()->isPlaying());
    }

    void oneAtATimeOrOnTopOfEachOther()
    {
        App app;
        app.settings.setSingleSoundMode(false);
        app.player()->play(app.file("long.wav"));
        app.player()->play(app.file("short.wav"));
        QCOMPARE(app.player()->voices().size(), 2);
        // On top of itself too. It used to start over, and that was taken for
        // the overlap not working at all.
        app.player()->play(app.file("short.wav"));
        app.player()->play(app.file("short.wav"));
        QCOMPARE(app.player()->voices().size(), 4);
        QCOMPARE(app.tile(app.file("short.wav"))->copies(), 3);
        QCOMPARE(app.tile(app.file("long.wav"))->copies(), 1);
        QCOMPARE(app.player()->echoesOf(app.file("short.wav")).size(), 2);
        // Pause is for all the copies, or the sound would go on under it.
        app.player()->setPaused(app.file("short.wav"), true);
        for (const Player::Voice &voice : app.player()->voices()) {
            QCOMPARE(voice.paused, voice.path == app.file("short.wav"));
        }
        app.settings.setSingleSoundMode(true);
        app.player()->play(app.file("long.wav"));
        QCOMPARE(app.player()->voices().size(), 1);
    }

    /// The engine drops what it has no place for. A press must not be what is
    /// dropped.
    void hammeringNeverRunsOutOfVoices()
    {
        App app;
        app.settings.setSingleSoundMode(false);
        for (int i = 0; i < 100; ++i) {
            app.player()->play(app.file("long.wav"));
        }
        QCOMPARE(app.player()->latest()->turn, quint64(100));
        QVERIFY(app.player()->voices().size() < kMaxVoices);
    }

    /// One out of several is stopped from its own menu, with all its copies, and
    /// the others go on. What is silent has nothing to stop.
    void oneOfManyCanBeStopped()
    {
        App app;
        app.settings.setSingleSoundMode(false);
        app.player()->play(app.file("long.wav"));
        app.player()->play(app.file("long.wav"));
        app.player()->play(app.file("short.wav"));
        const QString words = QStringLiteral("Stop this sound");
        App::chooseFromMenu(words);
        App::press(app.tile(app.file("long.wav")), {40, 40}, Qt::RightButton);
        QVERIFY(!app.player()->find(app.file("long.wav")));
        QVERIFY(app.player()->find(app.file("short.wav")));
        QStringList offered;
        QTimer::singleShot(60, qApp, [&offered] {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            QVERIFY(menu);
            for (QAction *action : menu->actions()) {
                offered << action->text();
            }
            menu->close();
        });
        App::press(app.tile(app.file("long.wav")), {40, 40}, Qt::RightButton);
        QVERIFY(offered.contains(QStringLiteral("Rename")) && !offered.contains(words));
    }

    /// "With several short sounds the field jumps to and fro, and that is
    /// unpleasant." Whatever is playing and however much of it, nothing in the bar
    /// moves: neither the lamps nor any button.
    void barStandsStillWhateverPlays()
    {
        App app;
        app.settings.setSingleSoundMode(false);
        app.window->resize(1600, 820);
        auto *bar = app.find<PlayerBar>();
        writeWav(app.file("phrase.wav"), 300);
        // "Stop" lights up for as long as there is something to stop.
        const auto calls = [bar] {
            QAbstractButton *stop = button(bar, "Stop everything");
            const QImage picture = stop->grab().toImage();
            return picture.pixelColor(QPoint(6, stop->height() / 2) * picture.devicePixelRatio()) == Theme::now().text;
        };
        const auto places = [bar] {
            QMap<QString, QRect> all{{QStringLiteral("lamps"), bar->lamps()->geometry()}};
            for (QAbstractButton *b : bar->findChildren<QAbstractButton *>(Qt::FindDirectChildrenOnly)) {
                if (b->isVisible()) {
                    all.insert(b->text() + b->toolTip(), b->geometry());
                }
            }
            return all;
        };
        for (const Place place : {Place::Sounds, Place::Speech}) {
            app.window->openPlace(place);
            QTest::qWait(30);
            App::press(app.tile(app.file("long.wav")), {40, 40});
            const QMap<QString, QRect> before = places();
            QVERIFY(bar->lamps()->isVisible() && before.size() >= 5);
            QTRY_VERIFY(!calls());
            const auto same = [&](const char *when) {
                const QMap<QString, QRect> now = places();
                QVERIFY2(bar->lamps()->isVisible(), when);
                for (auto it = now.begin(); it != now.end(); ++it) {
                    QVERIFY2(!before.contains(it.key()) || before.value(it.key()) == it.value(),
                             qPrintable(it.key() + QLatin1String(when)));
                }
            };
            for (int i = 0; i < 5; ++i) {
                app.player()->play(app.file(i % 2 ? "short.wav" : "Memes/one.wav"));
                same(" with several sounds");
            }
            QTRY_VERIFY(calls());
            app.player()->playPhrase(app.file("phrase.wav"), QStringLiteral("a phrase"), 1);
            QCOMPARE(bar->shown().source, PlayerBar::Source::Phrase);
            same(" with a phrase");
            app.player()->stopAll();
            QCOMPARE(bar->shown().source, PlayerBar::Source::Library);
            same(" after all of it");
        }
    }

    void modeIsChosenByName()
    {
        App app;
        app.settings.setSingleSoundMode(true);
        app.window->openPlace(Place::Settings);
        QCoreApplication::processEvents(); // laid out, as it is for a hand
        QWidget *mode = named(app.find<SettingsPage>(), "When another sound is started");
        QVERIFY(mode);
        App::press(mode, {mode->width() - 20, 18});
        QVERIFY(!app.settings.singleSoundMode());
        App::press(mode, {20, 18});
        QVERIFY(app.settings.singleSoundMode());
    }

    /// The key is what one looks at a sound for. The buttons that come up under
    /// the mouse used to take its place.
    void keyStaysWhenPointedAt()
    {
        App app;
        const QString path = app.file("short.wav");
        app.settings.setHotkeyBindings({{QLatin1String(kSoundActionPrefix) + path, "77"}});
        for (const auto style : {SoundGrid::Style::Tiles, SoundGrid::Style::Rows}) {
            app.grid()->setStyle(style);
            QTest::qWait(450); // it has arrived, and its wave has grown
            SoundTile *tile = app.tile(path);
            const bool row = style == SoundGrid::Style::Rows;
            const QRect cap(tile->width() - (row ? 100 : 34), row ? 9 : 10, 24, 23);
            QCOMPARE(tile->toolAt(cap.center()), SoundTile::Tool::None);
            // What differs between the key and its ground, before and after.
            const auto ink = [&] {
                const QImage shot = tile->grab(cap).toImage();
                int marked = 0;
                for (int y = 0; y < shot.height(); ++y) {
                    for (int x = 0; x < shot.width(); ++x) {
                        marked += qGray(shot.pixel(x, y)) > 110 ? 1 : 0;
                    }
                }
                return marked;
            };
            const int before = ink();
            QVERIFY2(before > 40, qPrintable(QString::number(before)));
            QEnterEvent enter({20, 20}, {20, 20}, {20, 20});
            QApplication::sendEvent(tile, &enter);
            QTest::qWait(250);
            QVERIFY2(std::abs(ink() - before) < before / 4, qPrintable(QStringLiteral("%1 → %2").arg(before).arg(ink())));
            QEvent leave(QEvent::Leave);
            QApplication::sendEvent(tile, &leave);
        }
    }

    void tileCanBeDraggedIntoACategory()
    {
        App app;
        QWidget *memes = categoryRow(app, "Memes");
        QVERIFY(memes);
        App::drag(app.tile(app.file("short.wav")), {60, 40},
                  memes->mapToGlobal(memes->rect().center()));
        QVERIFY(QFile::exists(app.file("Memes/short.wav")));
        QVERIFY(!QFile::exists(app.file("short.wav")));
        // It is seen flying there, and nothing is left of it afterwards.
        const auto flying = [&app] {
            const auto all = app.window->centralWidget()->findChildren<QWidget *>(Qt::FindDirectChildrenOnly);
            return std::count_if(all.begin(), all.end(), [](QWidget *w) { return dynamic_cast<Flight *>(w); });
        };
        QCOMPARE(flying(), 1);
        QTRY_COMPARE(flying(), 0);
    }

    /// The colour runs through a phrase as it is being said.
    void phraseFillsAsItIsSaid()
    {
        App app;
        app.settings.setSpeechHistory({QStringLiteral("one long enough phrase to look at")});
        SpeechPage page(app.find<Speech>(), &app.settings);
        page.resize(600, 400);
        page.show();
        page.setSpeaking({{QStringLiteral("one long enough phrase to look at"), 0.5}});
        QTest::qWait(300);
        QWidget *bubble = nullptr;
        for (QAbstractButton *b : page.findChildren<QAbstractButton *>()) {
            bubble = b->text().startsWith(QLatin1String("one long")) ? b : bubble;
        }
        QVERIFY(bubble);
        const QImage shot = bubble->grab().toImage();
        const QColor accent = Theme::now().accent;
        QCOMPARE(shot.pixelColor(6, shot.height() / 2).rgb(), accent.rgb());
        QVERIFY(shot.pixelColor(shot.width() - 7, shot.height() / 2).rgb() != accent.rgb());
        app.settings.setSpeechHistory({});
    }

    /// Deleting by the key and taking it back. The name was handed on as a
    /// reference to "whatever is selected", and nothing was by then.
    void deletedByTheKeyAndTakenBack()
    {
        App app;
        App::press(app.tile(app.file("short.wav")), {40, 40});
        QTest::keyClick(app.window.get(), Qt::Key_Delete);
        QVERIFY(!QFile::exists(app.file("short.wav")));
        auto *toast = app.find<Toast>();
        QVERIFY(toast->isVisible());
        toast->findChild<Button *>()->click();
        QVERIFY(QFile::exists(app.file("short.wav")));
        QCOMPARE(app.grid()->selectedPath(), app.file("short.wav"));
    }

    /// The folder changes while a tile is in the hand. The tiles stand for
    /// other sounds then, and the wrong one would be carried off.
    void changedFolderEndsTheDrag()
    {
        App app;
        SoundTile *tile = app.tile(app.file("short.wav"));
        QWidget *memes = categoryRow(app, "Memes");
        App::send(tile, QEvent::MouseButtonPress, {60, 40}, Qt::LeftButton, Qt::LeftButton);
        QMouseEvent move(QEvent::MouseMove, {20, 70}, tile->mapToGlobal(QPointF(20, 70)),
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(tile, &move);
        QVERIFY(QApplication::overrideCursor());
        writeWav(app.file("another.wav"), 200);
        app.library.rescan();
        QVERIFY(!QApplication::overrideCursor()); // it used to stay a fist for good
        const QPoint over = memes->mapToGlobal(memes->rect().center());
        QMouseEvent release(QEvent::MouseButtonRelease, tile->mapFromGlobal(QPointF(over)), QPointF(over),
                            Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(tile, &release);
        QCOMPARE(QDir(app.file("Memes")).entryList(QDir::Files), QStringList{"one.wav"});
        QCOMPARE(app.grid()->count(), 3);
    }

    void tilesCanChangePlaces()
    {
        App app;
        const QStringList before = app.grid()->order();
        QCOMPARE(before.size(), 2);
        SoundTile *first = app.tile(before.first());
        SoundTile *second = app.tile(before.last());
        App::drag(first, {60, 40}, second->mapToGlobal(QPoint(60, 40)));
        QCOMPARE(app.grid()->order(), (QStringList{before.last(), before.first()}));
        app.library.rescan();
        QCOMPARE(app.grid()->order(), (QStringList{before.last(), before.first()}));
    }

    /// The service is updated and restarted under a running program. It used to
    /// reconnect from inside the news of the break, and the program crashed.
    void keysComeBackWithTheService()
    {
        if (!qEnvironmentVariableIsSet("PIPECAST_HOTKEYD_SOCKET")) {
            QSKIP("needs tests/with-private-pipewire.sh");
        }
        FakeKeyService keys;
        App app;
        QTRY_VERIFY(!keys.heard.isEmpty());
        app.settings.setHotkeyBindings(
            {{QLatin1String(kSoundActionPrefix) + app.file("short.wav"), "77"}});
        for (int round = 0; round < 3; ++round) {
            keys.heard.clear();
            keys.client->disconnectFromServer();
            QTRY_VERIFY(keys.heard.contains(QStringLiteral("WATCH 77")));
        }
        keys.say("DOWN 77 0 1");
        QTRY_VERIFY(app.player()->isPlaying());
    }

    /// A repeat is not a press: whatever has been turned to in the meantime
    /// stays in the timeline, and nothing else falls silent.
    void timelineFollowsPressesOnly()
    {
        App app;
        app.player()->play(app.file("long.wav"));
        QCOMPARE(app.grid()->selectedPath(), app.file("long.wav"));
        app.player()->play(app.file("short.wav"));
        QCOMPARE(app.grid()->selectedPath(), app.file("short.wav"));
        App::press(app.tile(app.file("long.wav")), {40, 40});
        app.player()->setLoop(true);
        QCOMPARE(app.grid()->selectedPath(), app.file("long.wav"));
    }

    void searchLooksInEveryCategory()
    {
        App app;
        auto *field = app.find<SearchField>();
        field->setText("one");
        QCOMPARE(app.grid()->order(), QStringList{app.file("Memes/one.wav")});
        field->clear();
        QCOMPARE(app.grid()->count(), 2);
    }

    void lettersGoIntoTheSearch()
    {
        App app;
        QTest::keyClick(app.window.get(), Qt::Key_O);
        QCOMPARE(app.find<SearchField>()->text(), QStringLiteral("o"));
        QTest::keyClick(app.find<SearchField>(), Qt::Key_Escape);
        QVERIFY(app.find<SearchField>()->text().isEmpty());
        // The digits of the keypad have sounds on them.
        QKeyEvent digit(QEvent::KeyPress, Qt::Key_3, Qt::KeypadModifier, QStringLiteral("3"));
        QApplication::sendEvent(app.window.get(), &digit);
        QVERIFY(app.find<SearchField>()->text().isEmpty());
    }

    void pictureCanBeRemoved()
    {
        App app;
        const QString path = app.file("short.wav");
        app.library.find(path)->setImagePath(QStringLiteral("/x.png"));
        app.library.save();
        app.library.rescan();
        QVERIFY(app.tile(path)->hasImage());
        App::chooseFromMenu(QStringLiteral("Take the picture away"));
        App::press(app.tile(path), {40, 40}, Qt::RightButton);
        QVERIFY(!app.tile(path)->hasImage());
        QVERIFY(app.library.find(path)->imagePath().isEmpty());
    }

    // --- the categories ----------------------------------------------------

    void categoriesCanBeRearranged()
    {
        App app;
        const QString root = SoundLibrary::rootCategoryLabel();
        QCOMPARE(app.library.categories(), (QStringList{root, "Memes", "Music"}));
        QWidget *music = categoryRow(app, "Music");
        QWidget *first = categoryRow(app, root);
        QVERIFY(music && first);
        App::drag(music, {60, 18}, first->mapToGlobal(QPoint(60, 6)));
        QCOMPARE(app.library.categories(), (QStringList{"Music", root, "Memes"}));
        // And the next start finds them where they were put.
        QCOMPARE(app.settings.categoryOrder(),
                 (QStringList{"Music", SoundLibrary::rootToken(), "Memes"}));
    }

    void renamedCategoryStaysOpen()
    {
        App app;
        auto *bar = app.find<Sidebar>();
        bar->setCurrentCategory(QStringLiteral("Memes"));
        Q_EMIT bar->categoryChanged(QStringLiteral("Memes"));
        Q_EMIT bar->categoryRenamed(QStringLiteral("Memes"), QStringLiteral("Jokes"));
        QCOMPARE(bar->currentCategory(), QStringLiteral("Jokes"));
        QVERIFY(app.tile(app.file("Jokes/one.wav")));
    }

    /// What the previous version has left in the settings: a main folder under
    /// another name, an order without it, and things that are no more.
    void oldSettingsAreUnderstood()
    {
        KConfigGroup old(KSharedConfig::openConfig(), "General");
        old.writeEntry("ColorScheme", "violet");
        old.writeEntry("TileStyle", "squares");
        old.writeEntry("Theme", "no-such-theme");
        old.writeEntry("SpeechBarOpen", true);
        App app(false, [](App &a) {
            QDir(a.dir.path()).mkdir("Memes");
            QDir(a.dir.path()).mkdir("Music");
            writeWav(a.file("short.wav"), 300);
            a.settings.setCategoryOrder({"Music", "Memes"});
            a.settings.setLastCategory(QStringLiteral("Main folder of old"));
        });
        const QString root = SoundLibrary::rootCategoryLabel();
        QCOMPARE(app.find<Sidebar>()->currentCategory(), root);
        QCOMPARE(app.library.categories(), (QStringList{root, "Music", "Memes"}));
        QCOMPARE(app.grid()->order(), QStringList{app.file("short.wav")});
        Theme::set(app.settings.theme());
        QCOMPARE(Theme::currentId(), Theme::usualId());
        old.deleteEntry("Theme");
    }

    void categoryIsNamedInPlace()
    {
        App app;
        auto *bar = app.find<Sidebar>();
        QVERIFY(button(bar, "New category"));
        button(bar, "New category")->click();
        auto *field = bar->findChild<QLineEdit *>();
        QVERIFY(field->isVisible());
        field->setText("Voices");
        QTest::keyClick(field, Qt::Key_Return);
        QVERIFY(QDir(app.file("Voices")).exists());
        QCOMPARE(bar->currentCategory(), QStringLiteral("Voices"));
    }

    // --- the timeline and the bar ------------------------------------------

    void marksArePutMovedAndPlayed()
    {
        App app;
        const QString path = app.file("long.wav");
        App::press(app.tile(path), {40, 40});
        QTRY_COMPARE(app.timeline()->durationMs(), 3000);
        Timeline *line = app.timeline();
        const int lane = line->height() - 8;
        App::press(line, {line->width() / 2, lane});
        QCOMPARE(app.library.find(path)->cuePoints().size(), 1);
        QVERIFY(std::abs(app.library.find(path)->startPositionMs() - 1500) < 20);
        App::drag(line, {line->width() / 2 + 4, lane},
                  line->mapToGlobal(QPoint(line->width() / 4 + 4, lane)));
        QVERIFY(std::abs(app.library.find(path)->startPositionMs() - 750) < 30);
        QVERIFY(!app.player()->isPlaying());
        App::press(line, {line->width() / 4 + 4, lane});
        QVERIFY(app.player()->isPlaying());
        QVERIFY(std::abs(app.player()->latest()->positionMs - 750) < 30);
    }

    /// From the menu of a sound to that sound playing: the press goes through
    /// the service both times.
    void keyIsGivenAndPressed()
    {
        if (!qEnvironmentVariableIsSet("PIPECAST_HOTKEYD_SOCKET")) {
            QSKIP("needs tests/with-private-pipewire.sh");
        }
        FakeKeyService keys;
        App app;
        QTRY_VERIFY(keys.client);
        QTRY_VERIFY(!keys.heard.isEmpty());
        const QString action = QLatin1String(kSoundActionPrefix) + app.file("short.wav");
        app.settings.setHotkeyBindings({{"stop-all", "82"},
            {QLatin1String(kSoundActionPrefix) + app.file("long.wav"), "77"}});

        App::chooseFromMenu(QStringLiteral("Give it a key"));
        App::press(app.tile(app.file("short.wav")), {40, 40}, Qt::RightButton);
        QTRY_VERIFY(keys.heard.contains(QStringLiteral("LEARN")));
        // The window hears the press as well, and there Delete means the trash.
        QTest::keyClick(app.window.get(), Qt::Key_Delete);
        QVERIFY(QFile::exists(app.file("short.wav")));
        // The service reports the press as a press too, and that one must not
        // play what the key was for until now.
        keys.say("DOWN 77 0 1");
        keys.say("LEARNED 77 0");
        QTRY_COMPARE(app.settings.hotkeyBindings().value(action), QStringLiteral("77"));
        QCOMPARE(app.settings.hotkeyBindings().size(), 2); // the other sound has lost it
        QVERIFY(!app.player()->isPlaying());
        QVERIFY(app.find<Toast>()->message().contains(QStringLiteral("long")));

        keys.say("DOWN 77 0 1");
        QTRY_VERIFY(app.player()->isPlaying());
        QCOMPARE(app.player()->latest()->path, app.file("short.wav"));
        keys.say("DOWN 82 0 1");
        QTRY_VERIFY(!app.player()->isPlaying());

        // The question does not outlive the reason to ask it. Whatever has been
        // pressed after that is not the answer.
        const auto ask = [&] {
            keys.heard.clear();
            App::chooseFromMenu(QStringLiteral("Key: Num 6"));
            App::press(app.tile(app.file("short.wav")), {40, 40}, Qt::RightButton);
            QTRY_VERIFY(keys.heard.contains(QStringLiteral("LEARN")));
            QVERIFY(app.find<KeyPrompt>()->isAsking());
        };
        const std::function<void()> ways[] = {
            [&] { app.window->openPlace(Place::Settings); app.window->openPlace(Place::Sounds); },
            [&] { app.window->hide(); app.window->reveal(); },
        };
        for (const auto &leave : ways) {
            ask();
            leave();
            QTRY_VERIFY(keys.heard.contains(QStringLiteral("CANCEL")));
            keys.say("LEARNED 71 0");
            QTest::qWait(50);
            QCOMPARE(app.settings.hotkeyBindings().value(action), QStringLiteral("77"));
        }
        ask();
        keys.client->disconnectFromServer();
        QTRY_VERIFY(app.find<Toast>()->message().contains(QStringLiteral("does not answer")));
        QTRY_VERIFY(keys.heard.contains(QStringLiteral("WATCH 77 82"))
                    || keys.heard.contains(QStringLiteral("WATCH 82 77")));
        QTest::qWait(420); // a moment after an answer nothing is taken for a key
        QTest::keyClick(app.window.get(), Qt::Key_O); // and the window hears again
        QCOMPARE(app.find<SearchField>()->text(), QStringLiteral("o"));
        app.find<SearchField>()->clear();

        // Esc is how one gets out of the question. To the service it is a key
        // like any other.
        keys.heard.clear();
        App::chooseFromMenu(QStringLiteral("Key: Num 6"));
        App::press(app.tile(app.file("short.wav")), {40, 40}, Qt::RightButton);
        QTRY_VERIFY(keys.heard.contains(QStringLiteral("LEARN")));
        keys.say("LEARNED 1 0");
        QTRY_VERIFY(!app.find<KeyPrompt>()->isAsking());
        QCOMPARE(app.settings.hotkeyBindings().value(action), QStringLiteral("77"));
    }

    /// "I pressed Esc to cancel, and the settings simply closed." The service
    /// hears of the key first and withdraws the question; the window hears of it
    /// next, with nothing being asked any more. Or the other way round.
    void escTakesTheQuestionBackAndNothingElse_data()
    {
        QTest::addColumn<bool>("serviceFirst");
        QTest::newRow("the service is first") << true;
        QTest::newRow("the window is first") << false;
    }
    void escTakesTheQuestionBackAndNothingElse()
    {
        if (!qEnvironmentVariableIsSet("PIPECAST_HOTKEYD_SOCKET")) {
            QSKIP("needs tests/with-private-pipewire.sh");
        }
        QFETCH(bool, serviceFirst);
        FakeKeyService keys;
        App app;
        QTRY_VERIFY(!keys.heard.isEmpty());
        const QString action = QLatin1String(kSoundActionPrefix) + app.file("short.wav");
        app.settings.setHotkeyBindings({{action, "77"}});
        auto *page = app.find<SettingsPage>();
        auto *prompt = app.find<KeyPrompt>();
        app.window->openPlace(Place::Settings);
        page->openSection(SettingsPage::Keys);
        QCoreApplication::processEvents();
        QWidget *key = named(page, "Num 6");
        QVERIFY(key);
        const auto esc = [&] {
            // To whatever has the keyboard, as it comes from the desktop.
            QWidget *to = QApplication::focusWidget();
            QTest::keyClick(to ? to : app.window.get(), Qt::Key_Escape);
        };
        App::press(key, key->rect().center());
        QVERIFY(prompt->isAsking() && prompt->isVisible());
        QTRY_VERIFY(keys.heard.contains(QStringLiteral("LEARN")));
        if (serviceFirst) {
            keys.say("LEARNED 1 0");
            QTRY_VERIFY(!prompt->isAsking());
            esc();
        } else {
            esc();
            QVERIFY(!prompt->isAsking());
            keys.say("LEARNED 1 0");
            QTest::qWait(60);
        }
        QVERIFY(page->isVisible()); // and that is the whole point
        QCOMPARE(app.settings.hotkeyBindings(), (QHash<QString, QString>{{action, "77"}}));
        QTRY_VERIFY(!prompt->isVisible());

        // Pressed beside the card: the same. On its button: the key goes.
        App::press(named(page, "Num 6"), {10, 10});
        QVERIFY(prompt->isAsking());
        App::press(prompt, {4, 4});
        QVERIFY(!prompt->isAsking());
        QCOMPARE(app.settings.hotkeyBindings().size(), 1);
        App::press(named(page, "Num 6"), {10, 10});
        for (QAbstractButton *b : prompt->findChildren<QAbstractButton *>()) {
            if (b->text() == QStringLiteral("Take Num 6 away")) {
                b->click();
            }
        }
        QVERIFY(app.settings.hotkeyBindings().isEmpty());
        QVERIFY(page->isVisible());

        // Once it is over Esc is itself again.
        QTRY_VERIFY(prompt->isOver() && !prompt->isVisible());
        esc();
        QVERIFY(!page->isVisible());
    }

    /// A key given in the settings to an action and not to a sound.
    void actionGetsAKeyToo()
    {
        if (!qEnvironmentVariableIsSet("PIPECAST_HOTKEYD_SOCKET")) {
            QSKIP("needs tests/with-private-pipewire.sh");
        }
        FakeKeyService keys;
        App app;
        QTRY_VERIFY(!keys.heard.isEmpty());
        auto *page = app.find<SettingsPage>();
        app.window->openPlace(Place::Settings);
        page->openSection(SettingsPage::Keys);
        QCoreApplication::processEvents();
        QWidget *none = named(page, "none");
        QVERIFY(none);
        App::press(none, none->rect().center());
        QTRY_VERIFY(keys.heard.contains(QStringLiteral("LEARN")));
        keys.say("LEARNED 82 0");
        QTRY_COMPARE(app.settings.hotkeyBindings().value(QStringLiteral("stop-all")), QStringLiteral("82"));
        QVERIFY(named(page, "Num 0"));
        QVERIFY(app.find<Toast>()->message().contains(QStringLiteral("Num 0")));
    }

    /// A mark pressed while listening alone used to start the sound for all.
    void markKeepsAPrivateListeningPrivate()
    {
        App app;
        const QString path = app.file("long.wav");
        app.library.find(path)->addCuePoint({QStringLiteral("there"), 1500});
        App::press(app.tile(path), {40, 40});
        QTRY_COMPARE(app.timeline()->durationMs(), 3000);
        app.player()->playPrivately(path);
        Timeline *line = app.timeline();
        App::press(line, {line->width() / 2 + 4, line->height() - 8});
        QCOMPARE(app.player()->voices().size(), 1);
        QVERIFY(!app.player()->latest()->isHeardByOthers());
        QCOMPARE(app.player()->latest()->positionMs, 1500);
    }

    void repeatIsInSight()
    {
        App app;
        QAbstractButton *loop = button(app.find<PlayerBar>(), "Repeat");
        QVERIFY(loop && loop->isVisible());
        loop->click();
        QVERIFY(app.player()->loop());
    }

    /// Held down, a key repeats itself. Enter would start the sound thirty times
    /// a second, and Delete would go through the folder.
    void heldKeyActsOnce()
    {
        App app;
        App::press(app.tile(app.file("long.wav")), {40, 40});
        const auto hold = [&](Qt::Key key) {
            for (int i = 0; i < 10; ++i) {
                QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier, QString(), i > 0);
                QApplication::sendEvent(app.window.get(), &press);
            }
        };
        hold(Qt::Key_Return);
        QCOMPARE(app.player()->latest()->turn, quint64(1));
        hold(Qt::Key_Space);
        QVERIFY(app.player()->latest()->paused);
        hold(Qt::Key_Right);
        QCOMPARE(app.grid()->selectedPath(), app.grid()->order().last()); // walking is what it is for
    }

    void pictureIsReadOnceAndFits()
    {
        App app;
        const QString picture = app.file("big.png");
        QImage big(4000, 3000, QImage::Format_RGB32);
        big.fill(Qt::red);
        QVERIFY(big.save(picture));
        const QString path = app.file("short.wav");
        app.library.find(path)->setImagePath(picture);
        app.grid()->updateImage(path, picture);
        SoundTile *tile = app.tile(path);
        QVERIFY(tile->hasImage());
        const auto red = [tile] { return tile->grab().toImage().pixelColor(tile->width() - 12, tile->height() / 2).red(); };
        QVERIFY(red() < 60); // it is being read somewhere else, and nobody waits for it
        QTRY_VERIFY(red() > 100);
        // From then on it is at hand, for another tile and after another category.
        app.grid()->updateImage(path, QString());
        app.grid()->updateImage(path, picture);
        QVERIFY(red() > 100);
        // What is written on it can be read even on snow.
        big.fill(Qt::white);
        QVERIFY(big.save(app.file("snow.png")));
        app.grid()->updateImage(path, app.file("snow.png"));
        QTRY_VERIFY(tile->grab().toImage().pixelColor(tile->width() - 4, tile->height() / 2).saturation() < 10
                    && red() > 90);
        QTest::qWait(300); // it has come in all the way
        const QImage snow = tile->grab().toImage();
        QVERIFY(Theme::contrast(Qt::white, snow.pixelColor(8, tile->height() / 2)) > 7);
        QVERIFY(Theme::contrast(Qt::white, snow.pixelColor(tile->width() - 8, tile->height() / 2)) > 3.5);
        // Moved away or deleted: the tile is an ordinary one again.
        app.grid()->updateImage(path, app.file("no such picture.png"));
        QVERIFY(red() < 60);
    }

    static QImage plainPicture(const QColor &colour, const QSize &size = {640, 360})
    {
        QImage picture(size, QImage::Format_RGB32);
        picture.fill(colour);
        return picture;
    }
    /// The colour a tile has in its upper right, where nothing is written.
    static QColor colourOn(const SoundTile *tile)
    {
        return const_cast<SoundTile *>(tile)->grab().toImage().pixelColor(tile->width() - 12, tile->height() / 2);
    }

    /// A record brings its cover along, and that is its picture without anybody
    /// doing anything. It can be taken away, and brought back.
    void pictureInTheFileIsShown()
    {
        App app(false, [](App &a) {
            writeWav(a.file("plain.wav"), 300);
            writeWav(a.file("record.wav"), 300);
            addCover(a.file("record.wav"), plainPicture(QColor(230, 20, 20)));
        });
        SoundTile *tile = app.tile(app.file("record.wav"));
        QTRY_VERIFY(tile->hasImage());
        QTRY_VERIFY(colourOn(tile).red() > 95 && colourOn(tile).green() < 60);
        QVERIFY(!app.tile(app.file("plain.wav"))->hasImage());
        QVERIFY(app.library.find(tile->path())->imagePath().isEmpty()); // nothing has been chosen
        QTRY_COMPARE(app.library.find(tile->path())->durationMs(), 300); // and it is still a sound

        App::chooseFromMenu(QStringLiteral("Take the picture away"));
        App::press(tile, {40, 40}, Qt::RightButton);
        QVERIFY(!tile->hasImage());
        app.library.save();
        app.library.rescan();
        QVERIFY(!app.tile(app.file("record.wav"))->hasImage()); // for good

        auto *picker = app.find<PicturePicker>();
        App::chooseFromMenu(QStringLiteral("Picture…"));
        App::press(tile, {40, 40}, Qt::RightButton);
        QVERIFY(picker->isVisible());
        press(picker, "From its file");
        QVERIFY(!picker->isVisible());
        QTRY_VERIFY(colourOn(tile).red() > 95);
        // Another file under the same name has another cover.
        writeWav(app.file("record.wav"), 400);
        addCover(app.file("record.wav"), plainPicture(QColor(20, 30, 230)));
        app.library.rescan();
        QTRY_VERIFY(colourOn(app.tile(app.file("record.wav"))).blue() > 95);
    }

    static void press(QWidget *in, const char *text)
    {
        for (QAbstractButton *b : in->findChildren<QAbstractButton *>()) {
            if (b->isVisible() && b->text() == QString::fromUtf8(text)) {
                App::press(b, b->rect().center());
                return;
            }
        }
        QFAIL(text);
    }

    /// Found on the web, chosen with one press, kept on the disk.
    void pictureIsFoundAndChosen()
    {
        FakePictures site;
        App app(false, [](App &a) {
            writeWav(a.file("Vine boom (slowed) [HD].wav"), 300);
            writeWav(a.file("other.wav"), 300);
        });
        app.window->resize(1500, 900);
        QTest::qWait(30);
        const QString path = app.file("Vine boom (slowed) [HD].wav");
        App::press(app.tile(path), {40, 40});
        auto *panel = app.find<SoundPanel>();
        auto *picker = app.find<PicturePicker>();
        QVERIFY(!picker->isVisible());
        press(panel, "Picture…");
        QVERIFY(picker->isVisible());
        QVERIFY(!named(picker, "From its file")); // it has none
        // It looks at once, for what the sound is called and not for its brackets.
        QTRY_VERIFY(!site.asked.isEmpty());
        QCOMPARE(site.asked.first(), QStringLiteral("/search/Vine-boom-gifs"));
        QTRY_VERIFY(named(picker, "picture 0"));
        QTRY_VERIFY(site.asked.filter(QStringLiteral("/still/")).size() >= 8);
        QTest::qWait(100);
        // Only what is in sight is fetched, and nothing that moves.
        const auto stills = site.asked.filter(QStringLiteral("/still/")).size();
        QVERIFY2(stills < 40, qPrintable(QString::number(stills)));
        QVERIFY(site.asked.filter(QStringLiteral("/moving/")).isEmpty());
        auto *scroll = picker->findChild<QScrollArea *>()->verticalScrollBar();
        scroll->setValue(scroll->maximum());
        QTRY_VERIFY(site.asked.contains(QStringLiteral("/still/p-49.png")));

        // Another word; the letters and the space are not for the sounds.
        auto *field = picker->findChild<QLineEdit *>();
        QVERIFY(field->hasFocus());
        site.asked.clear();
        field->selectAll();
        QTest::keyClicks(field, QStringLiteral("a cat"));
        QCOMPARE(field->text(), QStringLiteral("a cat"));
        QVERIFY(!app.player()->isPlaying());
        field->setText(QStringLiteral("кот в шляпе"));
        QTest::keyClick(field, Qt::Key_Return);
        QVERIFY(!app.player()->isPlaying());
        QTRY_VERIFY(!site.asked.isEmpty());
        QCOMPARE(site.asked.first(), QStringLiteral("/search/кот-в-шляпе-gifs"));
        QTRY_VERIFY(site.asked.contains(QStringLiteral("/still/p-3.png")));
        QWidget *third = named(picker, "picture 3");
        QTRY_VERIFY(alike(third->grab().toImage().pixelColor(20, 20), FakePictures::colourOf(3), 12)); // it has come
        App::press(third, third->rect().center());
        QVERIFY(!picker->isVisible());
        const QString kept = app.library.find(path)->imagePath();
        QVERIFY(QFile::exists(kept));
        QVERIFY(!kept.startsWith(app.dir.path())); // not among the sounds
        const QColor wanted = FakePictures::colourOf(3);
        QTRY_VERIFY(std::abs(colourOn(app.tile(path)).hue() - wanted.hue()) < 12);
        QTRY_COMPARE(panel->shown().imagePath, kept);

        // Replaced, the old one does not stay behind for nothing. Taken away, neither.
        const QString own = app.file("mine.png");
        QVERIFY(plainPicture(QColor(20, 200, 40)).save(own));
        press(panel, "Picture…");
        drop(app, picker->mapTo(app.window.get(), picker->rect().center()), own);
        QVERIFY(!picker->isVisible());
        QVERIFY(!QFile::exists(kept));
        const QString second = app.library.find(path)->imagePath();
        QVERIFY(QFile::exists(second) && second != own);
        QFile::remove(own); // it has been kept, and does not need the original
        QTRY_VERIFY(colourOn(app.tile(path)).green() > 80 && colourOn(app.tile(path)).red() < 60);
        press(panel, "Picture…");
        press(picker, "No picture");
        QVERIFY(!app.tile(path)->hasImage());
        QVERIFY(!QFile::exists(second));
    }

    static void drop(App &app, const QPoint &at, const QString &file)
    {
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(file)});
        QDragEnterEvent enter(QPointF(at), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(app.window.get(), &enter);
        QVERIFY(enter.isAccepted());
        QDropEvent event(QPointF(at), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(app.window.get(), &event);
    }

    void pictureIsDroppedOnItsSound()
    {
        App app;
        const QString path = app.file("short.wav");
        const QString picture = app.file("mine.png");
        QVERIFY(plainPicture(QColor(230, 20, 20)).save(picture));
        SoundTile *tile = app.tile(path);
        const QStringList before = app.grid()->order();
        drop(app, tile->mapTo(app.window.get(), QPoint(30, 30)), picture);
        QTRY_VERIFY(colourOn(tile).red() > 95);
        QCOMPARE(app.grid()->order(), before);
        QVERIFY(!app.tile(app.file("long.wav"))->hasImage());
        // Beside the tiles it is no sound, as before.
        drop(app, QPoint(300, 560), picture);
        QCOMPARE(app.grid()->order(), before);
    }

    void pictureSearchTellsWhatIsWrong()
    {
        FakePictures site;
        App app;
        const QString path = app.file("short.wav");
        auto *picker = app.find<PicturePicker>();
        const auto says = [picker] {
            for (Label *label : picker->findChildren<Label *>()) {
                if (label->isVisible()) {
                    return label->text();
                }
            }
            return QString();
        };
        const auto ask = [&] { picker->dismiss(); picker->ask({path, QStringLiteral("short")}); };
        site.status = 403;
        ask();
        QTRY_COMPARE(says(), QStringLiteral("Tenor does not let programs in just now"));
        site.status = 200;
        site.newLayout = true;
        ask();
        QTRY_VERIFY(says().startsWith(QStringLiteral("Tenor has changed its pages")));
        site.newLayout = false;
        picker->search(QStringLiteral("nothing"));
        QTRY_VERIFY(says().startsWith(QStringLiteral("Nothing found")));
        site.server.close();
        ask();
        QTRY_VERIFY(says().startsWith(QStringLiteral("No answer")));
        // Pressed beside it, or Esc: it closes, and nothing else does.
        app.player()->play(app.file("long.wav"));
        QTest::keyClick(picker->findChild<QLineEdit *>(), Qt::Key_Escape);
        QVERIFY(!picker->isVisible() && app.player()->isPlaying());
        ask();
        App::press(picker, {3, 3});
        QVERIFY(!picker->isVisible());
        // As narrow as the window can be, everything is still inside.
        app.window->resize(430, 460);
        QTest::qWait(30);
        ask();
        for (QWidget *w : picker->findChildren<QWidget *>(Qt::FindDirectChildrenOnly)) {
            QVERIFY(!w->isVisible() || picker->rect().contains(w->geometry()));
        }
    }

    /// From sound to sound nothing in the panel moves: a name of two lines used to
    /// push everything below it down.
    void nothingLiesInTheTray()
    {
        App app(false, [](App &app) {
            writeWav(app.file("mix.wav"), 20000);
            writeWav(app.file("short.wav"), 300);
            app.decoder.setBudget(1u << 20);
        });
        const QString mix = app.file("mix.wav");
        const auto megabytes = [&app] { return double(app.decoder.usedBytes()) / (1 << 20); };
        App::press(app.tile(mix), {40, 20});
        app.player()->stopAll();
        QTRY_COMPARE(app.timeline()->durationMs(), 20000);
        QVERIFY(megabytes() > 3);

        // Another one is selected: the first is of no use to anybody.
        App::press(app.tile(app.file("short.wav")), {40, 20});
        app.player()->stopAll();
        QTRY_COMPARE(app.timeline()->durationMs(), 300);
        QTRY_VERIFY(megabytes() < 1);

        // Nor is one that is selected in a window nobody sees. It is there again
        // together with the window.
        App::press(app.tile(mix), {40, 20});
        app.player()->stopAll();
        QTRY_VERIFY(megabytes() > 3);
        app.window->hide();
        QTRY_VERIFY(megabytes() < 1);
        app.window->show();
        QTRY_COMPARE(app.timeline()->durationMs(), 20000);
        QTRY_VERIFY(megabytes() > 3);
    }

    void panelStaysPutFromSoundToSound()
    {
        App app(false, [](App &a) {
            writeWav(a.file("spy.wav"), 300);
            writeWav(a.file("This arsonist is a spy, and nobody has noticed it.wav"), 300);
        });
        app.window->resize(1500, 820);
        QTest::qWait(30);
        auto *panel = app.find<SoundPanel>();
        const auto places = [panel] {
            QList<QRect> all;
            for (QWidget *w : panel->findChildren<QWidget *>(Qt::FindDirectChildrenOnly)) {
                if (w->isVisible()) {
                    all << w->geometry();
                }
            }
            return all;
        };
        App::press(app.tile(app.file("spy.wav")), {40, 40});
        const QList<QRect> before = places();
        QVERIFY(before.size() > 6);
        App::press(app.tile(app.file("This arsonist is a spy, and nobody has noticed it.wav")), {40, 40});
        QCOMPARE(places(), before);
    }

    void nameIsChangedInTheBar()
    {
        App app;
        App::press(app.tile(app.file("short.wav")), {40, 40});
        QTest::keyClick(app.window.get(), Qt::Key_F2);
        auto *field = app.find<PlayerBar>()->findChild<QLineEdit *>();
        QVERIFY(field->isVisible());
        field->setText("brief");
        QTest::keyClick(field, Qt::Key_Return);
        QVERIFY(QFile::exists(app.file("brief.wav")));
        QCOMPARE(app.grid()->selectedPath(), app.file("brief.wav"));
    }

    static QWidget *named(QWidget *in, const QString &name)
    {
        for (QWidget *w : in->findChildren<QWidget *>()) {
            if (w->accessibleName() == name && w->isVisible()) {
                return w;
            }
        }
        return nullptr;
    }

    static QString textIn(QWidget *page)
    {
        for (QLabel *label : page->findChildren<QLabel *>()) {
            if (label->isVisible()) {
                return label->text();
            }
        }
        return {};
    }
    static void pressPlus(QWidget *row) { App::press(row, {row->width() - 20, 27}); }
    static qint64 playingMs(const App &app)
    {
        const Player::Voice *voice = app.player()->latest();
        return voice && voice->data && voice->data->isComplete() ? voice->data->durationMs() : 0;
    }

    /// From opening the catalog to the sound lying in the folder, with the
    /// listening volume in between.
    void catalogIsListenedToAndAddedFrom()
    {
        FakeSite site;
        App app;
        app.settings.setCatalogVolume(70);
        auto *page = app.find<CatalogPage>();
        QVERIFY(site.asked.isEmpty()); // nobody has opened it yet
        app.window->openPlace(Place::Catalog);
        QTRY_VERIFY(named(page, "Metal pipe falling"));
        QCOMPARE(site.asked, QStringList{site.address() + "/en/index/us/"});
        QVERIFY(named(page, "Rock & roll"));
        QVERIFY(named(page, "Don't"));

        QWidget *row = named(page, "Metal pipe falling");
        App::press(row, {80, 20});
        QTRY_VERIFY(app.player()->isPlaying());
        QCOMPARE(app.player()->latest()->kind, Player::Kind::Catalog);
        QVERIFY(!app.player()->latest()->isHeardByOthers());

        QVERIFY(page->findChild<Slider *>()->isVisible());
        QSignalSpy changed(page, &CatalogPage::gainChanged);
        page->findChild<Slider *>()->setValue(20);
        QCOMPARE(app.settings.catalogVolume(), 20);
        QCOMPARE(changed.size(), 1);
        QVERIFY(std::abs(page->gain() - 0.2f) < 0.001f);

        using Adding = PlayerBar::Shown::Adding;
        const auto adding = [&app] { return app.find<PlayerBar>()->shown().adding; };
        QCOMPARE(adding(), Adding::Can);
        pressPlus(row);
        QCOMPARE(adding(), Adding::Coming);
        pressPlus(row); // an impatient hand; it used to add it twice
        QTRY_VERIFY(app.library.find(app.file("Metal pipe falling.wav")));
        QCOMPARE(adding(), Adding::Done);
        pressPlus(row);
        QTest::qWait(150);
        QVERIFY(!QFile::exists(app.file("Metal pipe falling (2).wav")));

        // Thrown away and wanted after all: it can be taken again.
        app.library.moveToTrash(app.library.indexOfPath(app.file("Metal pipe falling.wav")));
        QCOMPARE(adding(), Adding::Can);
        pressPlus(row);
        QTRY_VERIFY(app.library.find(app.file("Metal pipe falling.wav")));

        // Leaving the page is the end of listening: there would be nothing on
        // the screen to say where the sound comes from.
        app.window->openPlace(Place::Sounds);
        QVERIFY(!app.player()->isPlaying());
    }

    /// Each goes after everything that is there already, and so does one that has been
    /// here before.
    void addedFromTheCatalogGoesToTheEnd()
    {
        FakeSite site;
        App app;
        app.window->openPlace(Place::Catalog);
        auto *page = app.find<CatalogPage>();
        QTRY_VERIFY(named(page, "Metal pipe falling"));
        const auto standing = [&app] {
            QStringList names;
            for (const QString &path : app.grid()->order()) {
                names << QFileInfo(path).completeBaseName();
            }
            return names;
        };
        const QStringList before = standing();
        QCOMPARE(before.size(), 2);
        for (const char *name : {"Rock & roll", "Don't", "Metal pipe falling"}) {
            pressPlus(named(page, QLatin1String(name)));
            QTRY_VERIFY(app.library.find(app.file(QByteArray(name) + ".wav")));
        }
        QCOMPARE(standing(), before + QStringList({"Rock & roll", "Don't", "Metal pipe falling"}));
        QVERIFY(QFile::remove(app.file("Rock & roll.wav")));
        app.library.rescan();
        pressPlus(named(page, "Rock & roll"));
        QTRY_VERIFY(app.library.find(app.file("Rock & roll.wav")));
        QCOMPARE(standing(), before + QStringList({"Don't", "Metal pipe falling", "Rock & roll"}));
    }

    /// Taken back from another category, a sound stands where it did, whether the
    /// order here is by hand or by the alphabet.
    void soundIsTakenBackToItsPlace()
    {
        App app(false, [](App &a) {
            QDir(a.dir.path()).mkdir("Memes");
            for (const char *name : {"a.wav", "b.wav", "c.wav", "d.wav", "Memes/k.wav", "Memes/z.wav"}) {
                writeWav(a.file(name), 200);
            }
        });
        const auto thereAndBack = [&app] {
            const QStringList before = app.grid()->order();
            QCOMPARE(before.size(), 4);
            const QString file = QFileInfo(before.at(1)).fileName();
            QWidget *memes = categoryRow(app, "Memes");
            App::drag(app.tile(before.at(1)), {60, 40}, memes->mapToGlobal(memes->rect().center()));
            QCOMPARE(app.grid()->count(), 3);
            QString last;
            for (const Sound &sound : app.library.sounds()) {
                last = sound.category() == "Memes" ? sound.path() : last;
            }
            QCOMPARE(last, app.file("Memes/") + file);
            app.find<Toast>()->findChild<Button *>()->click();
            QCOMPARE(app.grid()->order(), before);
        };
        thereAndBack();
        QStringList byHand = app.grid()->order();
        std::reverse(byHand.begin(), byHand.end());
        app.library.reorderCategory({}, byHand);
        QCOMPARE(app.grid()->order(), byHand);
        thereAndBack();
    }

    /// Half of the site is called "Vine boom". The file a preview was kept in
    /// used to be called after the title, and the second one played the first.
    void sameNameIsNotTheSameSound()
    {
        FakeSite site;
        App app;
        auto *page = app.find<CatalogPage>();
        app.window->openPlace(Place::Catalog);
        QTRY_VERIFY(named(page, "Bruh"));
        QList<QWidget *> both;
        for (QWidget *w : page->findChildren<QWidget *>()) {
            if (w->accessibleName() == QLatin1String("Bruh")) {
                both << w;
            }
        }
        QCOMPARE(both.size(), 2);
        App::press(both.first(), {80, 20});
        QTRY_COMPARE(playingMs(app), FakeSite::lengthOf(3));
        App::press(both.last(), {80, 20});
        QTRY_COMPARE(playingMs(app), FakeSite::lengthOf(4));

        // Both are wanted, at once and in different categories. Each is told
        // about with the category it went into.
        site.soundDelayMs = 120;
        QSignalSpy added(page, &CatalogPage::added);
        pressPlus(both.first());
        page->findChild<Choice *>()->setCurrentIndex(1);
        pressPlus(both.last());
        QTRY_COMPARE(added.size(), 2);
        QStringList where{added.at(0).at(1).toString(), added.at(1).at(1).toString()};
        where.sort();
        QStringList expected{SoundLibrary::rootCategoryLabel(), "Memes"};
        expected.sort();
        QCOMPARE(where, expected);
        QVERIFY(QFile::exists(app.file("Bruh.wav")) && QFile::exists(app.file("Memes/Bruh.wav")));
    }

    /// A slow answer must not start over what was asked for after it.
    void slowPreviewComesTooLate()
    {
        FakeSite site;
        App app;
        auto *page = app.find<CatalogPage>();
        app.window->openPlace(Place::Catalog);
        QTRY_VERIFY(named(page, "Airhorn"));
        site.soundDelayMs = 250;
        App::press(named(page, "Airhorn"), {80, 20});
        QTest::qWait(60); // it is on its way
        site.soundDelayMs = 0;
        App::press(named(page, "Drum roll"), {80, 20});
        QTRY_COMPARE(playingMs(app), FakeSite::lengthOf(7));
        QTest::qWait(350);
        QCOMPARE(app.player()->voices().size(), 1);
        QCOMPARE(playingMs(app), FakeSite::lengthOf(7));
    }

    /// The site does not say how many there are, and we do not make it up.
    void pagesEndWhereTheyEnd()
    {
        FakeSite site;
        App app;
        auto *page = app.find<CatalogPage>();
        app.window->openPlace(Place::Catalog);
        QTRY_VERIFY(named(page, "Vine boom"));
        page->search(QStringLiteral("a+b"));
        QTRY_VERIFY(said(page, "Found: at least 36"));
        QCOMPARE(site.asked.last(), site.address() + "/en/search/?name=a%2Bb"); // a plus, not a space
        page->findChild<QSpinBox *>()->setValue(40); // far past the end
        QTRY_VERIFY(said(page, "That was the last page"));
        QVERIFY(named(page, "Vine boom"));
        QCOMPARE(page->findChild<QSpinBox *>()->value(), 1);
        QAbstractButton *next = button(page, "Next page");
        next->click();
        QTRY_VERIFY(named(page, "Sound 40"));
        next->click();
        QTRY_VERIFY(named(page, "Sound 81"));
        QVERIFY(said(page, "Found: 82"));
        QVERIFY(!next->isEnabled());
        page->search(QStringLiteral("nothing"));
        QTRY_VERIFY(said(page, "Nothing found"));
        QVERIFY(!named(page, "Sound 81"));
    }
    static bool said(QWidget *in, const char *beginning)
    {
        for (Label *label : in->findChildren<Label *>()) {
            if (label->isVisible() && label->text().startsWith(QLatin1String(beginning))) {
                return true;
            }
        }
        return false;
    }

    void catalogTellsWhatIsWrong_data()
    {
        QTest::addColumn<int>("status");
        QTest::addColumn<bool>("newLayout");
        QTest::addColumn<QString>("words");
        QTest::newRow("not let in")   << 403 << false << "does not let programs in";
        QTest::newRow("too often")    << 429 << false << "does not let programs in";
        QTest::newRow("broken")       << 500 << false << "did not answer";
        QTest::newRow("another look") << 200 << true  << "pages have changed";
    }
    void catalogTellsWhatIsWrong()
    {
        QFETCH(int, status);
        QFETCH(bool, newLayout);
        QFETCH(QString, words);
        FakeSite site;
        site.status = status;
        site.newLayout = newLayout;
        App app;
        app.window->openPlace(Place::Catalog);
        auto *page = app.find<CatalogPage>();
        QTRY_VERIFY2(textIn(page).contains(words), qPrintable(textIn(page)));
        site.status = 200; // and once it is over, one press is enough
        site.newLayout = false;
        for (Button *b : page->findChildren<Button *>()) {
            if (b->text() == QStringLiteral("Try again")) {
                b->click();
            }
        }
        QTRY_VERIFY(named(page, "Airhorn"));
        QVERIFY(textIn(page).isEmpty());
    }

    /// Files dropped on the window go where one is looking.
    void droppedFilesAreTakenIn()
    {
        App app;
        QTemporaryDir from;
        writeWav(from.filePath("short.wav"), 200); // the name is taken already
        writeWav(from.filePath("fresh.wav"), 200);
        QFile text(from.filePath("notes.txt"));
        QVERIFY(text.open(QIODevice::WriteOnly));
        text.write("not a sound");
        text.close();
        const auto drop = [&](const QStringList &names) {
            QMimeData data;
            QList<QUrl> urls;
            for (const QString &name : names) {
                urls << QUrl::fromLocalFile(from.filePath(name));
            }
            data.setUrls(urls);
            // Qt delivers a drop only to what has been entered.
            QDragEnterEvent enter(QPointF(300, 300), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(app.window.get(), &enter);
            QVERIFY(enter.isAccepted());
            QDropEvent event(QPointF(300, 300), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(app.window.get(), &event);
        };
        drop({"short.wav", "fresh.wav", "notes.txt"});
        QVERIFY(app.library.find(app.file("short (2).wav")));
        QVERIFY(app.library.find(app.file("fresh.wav")));
        QVERIFY(!QFile::exists(app.file("notes.txt")));
        QCOMPARE(app.grid()->count(), 4);
        QVERIFY(QFile::exists(from.filePath("fresh.wav"))); // copied, not taken away
        drop({"notes.txt"});
        QVERIFY(app.find<Toast>()->message().contains(QStringLiteral("None of these")));
        app.find<Sidebar>()->setCurrentCategory("Memes");
        Q_EMIT app.find<Sidebar>()->categoryChanged("Memes");
        drop({"fresh.wav"});
        QVERIFY(app.library.find(app.file("Memes/fresh.wav")));
    }

    /// The voice is what one is heard by, so this has to be right the first
    /// time. The system's commands are stand-ins that write down what they were
    /// asked for.
    void microphoneIsChosen()
    {
        QTemporaryDir commands;
        const QString log = commands.filePath("log");
        const auto script = [&](const char *name, const QByteArray &body) {
            QFile file(commands.filePath(QLatin1String(name)));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("#!/bin/sh\n" + body);
            file.close();
            file.setPermissions(QFile::ReadOwner | QFile::ExeOwner);
        };
        script("pactl", "[ \"$LC_ALL\" = C.UTF-8 ] || exit 0\ncat <<X\nSource #1\n\tName: pipecast_mic\n"
            "\tDescription: Ours\nSource #2\n\tName: alsa.usb\n\tDescription: Headset\nSource #3\n"
            "\tName: out.monitor\n\tDescription: Monitor\nSource #4\n\tName: easyeffects_source\n"
            "\tDescription: Easy Effects\nX\n");
        script("systemctl", "echo \"$@\" >> " + log.toUtf8() + "\n[ -e " + log.toUtf8() + ".broken ] && "
            "{ echo 'Unit not found' >&2; exit 5; }\nexit 0\n");
        const QByteArray path = qgetenv("PATH");
        qputenv("PATH", commands.path().toUtf8() + ":" + path);
        const auto restore = qScopeGuard([&] { qputenv("PATH", path); });
        QVERIFY(VirtualMic::setConfiguredSource("alsa.usb", nullptr));

        App app;
        app.window->openPlace(Place::Settings);
        auto *page = app.find<SettingsPage>();
        page->showMicrophone();
        QCoreApplication::processEvents();
        auto *source = qobject_cast<Choice *>(named(page, "The voice is taken from"));
        QVERIFY(source);
        QCOMPARE(source->count(), 2); // neither ours, which would be a loop, nor an output
        QCOMPARE(source->itemText(0), QStringLiteral("Easy Effects, processed"));
        QCOMPARE(source->currentText(), QStringLiteral("Headset"));
        const auto choose = [&](const char *answer) {
            source->setCurrentIndex(0);
            Q_EMIT source->activated(0);
            for (Button *b : page->findChildren<Button *>()) {
                if (b->text() == QLatin1String(answer) && b->isVisible()) {
                    b->click();
                    return;
                }
            }
            QFAIL(answer);
        };
        choose("Leave it");
        QCOMPARE(source->currentText(), QStringLiteral("Headset"));
        QVERIFY(!QFile::exists(log)); // nothing has been touched without a yes

        // It does not work: the old one stays, on the screen and in fact.
        QFile broken(log + ".broken");
        QVERIFY(broken.open(QIODevice::WriteOnly));
        broken.close();
        QString said;
        QTimer::singleShot(200, qApp, [&said] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            QVERIFY(box);
            said = box->text();
            box->close();
        });
        choose("Switch over");
        QCOMPARE(said, QStringLiteral("Unit not found"));
        QCOMPARE(VirtualMic::configuredSource(), QStringLiteral("alsa.usb"));
        QCOMPARE(source->currentText(), QStringLiteral("Headset"));

        broken.remove();
        choose("Switch over");
        QCOMPARE(VirtualMic::configuredSource(), QStringLiteral("easyeffects_source"));
        QCOMPARE(source->currentText(), QStringLiteral("Easy Effects, processed"));
        QFile asked(log);
        QVERIFY(asked.open(QIODevice::ReadOnly));
        QCOMPARE(asked.readAll(), QByteArray("--user restart pipecast-micbridge\n").repeated(2));
        qputenv("PATH", commands.path().toUtf8()); // and a system without systemd at all
        QFile::remove(commands.filePath("systemctl"));
        QString error;
        QVERIFY(!VirtualMic::changeSource("alsa.usb", &error));
        QVERIFY(!error.isEmpty());
        QCOMPARE(VirtualMic::configuredSource(), QStringLiteral("easyeffects_source"));
    }

    /// The volume of everything, in sight on every page. Its owner looked for
    /// it and did not find it.
    void overallVolumeIsAlwaysThere()
    {
        App app;
        auto *volume = app.find<MasterVolume>();
        const QList<Slider *> both = volume->findChildren<Slider *>();
        QCOMPARE(both.size(), 2);
        Slider *theirs = both.first();
        Slider *mine = both.last();
        for (const Place place : {Place::Sounds, Place::Catalog, Place::Speech, Place::Air, Place::Settings}) {
            if (place != Place::Catalog) { // that would go online
                app.window->openPlace(place);
            }
            QVERIFY2(theirs->isVisible(), qPrintable(QStringLiteral("place %1").arg(int(place))));
        }
        QVERIFY(!mine->isVisible());
        theirs->setValue(40);
        QVERIFY(std::abs(app.settings.micVolume() - 0.4f) < 0.001f);
        QVERIFY(std::abs(app.settings.monitorVolume() - 0.4f) < 0.001f);

        // Set apart, and together again. The link stays under the mouse, and so
        // does the line it stands in: the other one comes in above.
        app.window->openPlace(Place::Sounds);
        QTest::qWait(30);
        QAbstractButton *link = button(volume, "Set it apart");
        const QPoint held = link->mapToGlobal(QPoint(0, 0));
        const QPoint line = theirs->mapToGlobal(QPoint(0, 0));
        link->click();
        QTest::qWait(30);
        QCOMPARE(link->mapToGlobal(QPoint(0, 0)), held);
        QCOMPARE(mine->mapToGlobal(QPoint(0, 0)), line);
        QVERIFY(mine->isVisible());
        mine->setValue(90);
        QCOMPARE(theirs->value(), 40);
        QVERIFY(std::abs(app.settings.micVolume() - 0.4f) < 0.001f);
        QVERIFY(std::abs(app.settings.monitorVolume() - 0.9f) < 0.001f);
        button(volume, "One volume")->click();
        QTest::qWait(30);
        QCOMPARE(link->mapToGlobal(QPoint(0, 0)), held);
        QCOMPARE(mine->value(), 40); // yours follows theirs
        app.window->openPlace(Place::Settings);

        // A narrow window has no sidebar, and the volume comes along.
        app.window->resize(430, 620);
        QTest::qWait(50);
        QVERIFY(!app.find<Sidebar>()->isVisible());
        QVERIFY(theirs->isVisible()); // still in the settings
        app.window->openPlace(Place::Sounds);
        QVERIFY(theirs->isVisible());
        app.window->resize(880, 700);
        QTest::qWait(50);
        QVERIFY(theirs->isVisible() && app.find<Sidebar>()->isAncestorOf(theirs));
        theirs->setValue(100);
    }

    /// Scrolling a page past a slider must not turn what it sets.
    void wheelBelongsToTheScrollingPage()
    {
        QScrollArea area;
        auto *page = new QWidget;
        page->setFixedSize(200, 1000);
        auto *slider = new Slider(0, 100, 50, QStringLiteral("x"), page);
        slider->setGeometry(10, 10, 150, 26);
        slider->setValue(50);
        area.setWidget(page);
        area.resize(220, 200);
        area.show();
        const auto roll = [&] {
            const QPointF at(slider->rect().center());
            QWheelEvent wheel(at, slider->mapToGlobal(at), {}, {0, -120}, Qt::NoButton, Qt::NoModifier,
                              Qt::NoScrollPhase, false);
            QApplication::sendEvent(slider, &wheel);
        };
        roll();
        QCOMPARE(slider->value(), 50);
        page->setFixedSize(200, 100); // nothing to scroll any more
        QCoreApplication::processEvents();
        roll();
        QVERIFY(slider->value() < 50);
    }

    void colourOfACategoryIsChosen()
    {
        App app;
        auto *bar = app.find<Sidebar>();
        QTRY_VERIFY(!app.find<WaveCache>()->isBusy());
        QTest::qWait(450);
        SoundTile *tile = app.tile(app.file("long.wav"));
        QWidget *row = categoryRow(app, SoundLibrary::rootCategoryLabel());
        const QImage sound = tile->grab().toImage();
        const QImage square = row->grab(QRect(0, 0, 36, row->height())).toImage();
        QTimer::singleShot(80, qApp, [] {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            QVERIFY(menu);
            QWidget *hues = named(menu, "Colour");
            QVERIFY(hues);
            App::press(hues, {8 + 33 * 3 + 16, 21}); // the fourth of them
        });
        App::press(row, {18, 17}); // the colour itself opens it
        QCOMPARE(app.settings.categoryHues().value(SoundLibrary::rootToken()), 3);
        QTRY_VERIFY(row->grab(QRect(0, 0, 36, row->height())).toImage() != square);
        QCOMPARE(tile->grab().toImage(), sound); // that is the theme's business
        QCOMPARE(bar->currentCategory(), SoundLibrary::rootCategoryLabel());
    }

    /// One phrase over and over, with nothing but Enter.
    void phraseCanBeHammered()
    {
        App app;
        auto *page = app.find<SpeechPage>();
        auto *field = page->findChild<QLineEdit *>();
        if (!field->isEnabled()) {
            QSKIP("there is nothing to speak with here");
        }
        app.window->openPlace(Place::Speech);
        field->setText(QStringLiteral("gg"));
        // Faster than it can be made, and without a pause. Begun anew at every
        // press it would never be finished.
        QElapsedTimer hammering;
        hammering.start();
        while (!app.player()->isPlaying() && hammering.elapsed() < 2500) {
            QTest::keyClick(field, Qt::Key_Return);
            QTest::qWait(3);
        }
        QVERIFY(app.player()->isPlaying());
        QCOMPARE(field->text(), QStringLiteral("gg"));
        QCOMPARE(field->selectedText(), QStringLiteral("gg"));
        const quint64 first = app.player()->latest()->turn;
        for (quint64 i = 1; i <= 5; ++i) {
            QTest::keyClick(field, Qt::Key_Return);
            QCOMPARE(app.player()->latest()->turn, first + i); // at once, every time
        }
        QCOMPARE(app.player()->voices().size(), 6); // on top of each other, as asked for
        QTest::keyClicks(field, QStringLiteral("wp")); // and another phrase simply takes its place
        QCOMPARE(field->text(), QStringLiteral("wp"));

        // One at a time: the press cuts the last one short.
        app.settings.setSingleSoundMode(true);
        field->setText(QStringLiteral("gg"));
        QTest::keyClick(field, Qt::Key_Return);
        QCOMPARE(app.player()->voices().size(), 1);
        app.player()->stopAll();

        // Two different ones, the second while the first is still being made.
        // Both were asked for, so both are said, each under its own name.
        app.settings.setSingleSoundMode(false);
        field->setText(QStringLiteral("first one here"));
        QTest::keyClick(field, Qt::Key_Return);
        field->setText(QStringLiteral("then another"));
        QTest::keyClick(field, Qt::Key_Return);
        QTRY_COMPARE(app.player()->voices().size(), 2);
        QCOMPARE(app.player()->voices().first().title, QStringLiteral("first one here"));
        QCOMPARE(app.player()->voices().last().title, QStringLiteral("then another"));
        QVERIFY(app.player()->voices().first().path != app.player()->voices().last().path);
    }

    // --- a newer version ---------------------------------------------------

    static Button *buttonSaying(QWidget *in, const QString &text)
    {
        for (Button *button : in->findChildren<Button *>()) {
            if (button->isVisible() && button->text() == text) {
                return button;
            }
        }
        return nullptr;
    }

    /// From "is there a newer one" to "restart", in one line of the settings.
    void newVersionIsTakenInTheSettings()
    {
        FakeRelease release("echo ::build 30; sleep 0.6; echo ::build 90; echo new > \"$2/bin/pipecast\"\n");
        App app;
        app.find<Updater>()->setProgram(release.program());
        auto *page = app.find<SettingsPage>();
        app.window->openPlace(Place::Settings);
        page->openSection(SettingsPage::Program);
        QTest::qWait(400);
        Button *act = buttonSaying(page, QStringLiteral("Check for updates"));
        QVERIFY(act);
        App::press(act, {20, 15});
        QVERIFY(!act->isEnabled());
        QTRY_COMPARE(act->text(), QStringLiteral("Update"));
        QVERIFY(labelSaying(page, QStringLiteral("Version 99.0.0 is out")));
        QVERIFY(buttonSaying(page, QStringLiteral("What is new")));
        // The second of two quick presses was meant for the first.
        App::press(act, {20, 15});
        QVERIFY(!app.find<Updater>()->isBusy());
        QTest::qWait(400);
        App::press(act, {20, 15});
        QTRY_VERIFY(labelSaying(page, QStringLiteral("Building it: 30 %")));
        QCOMPARE(act->text(), QStringLiteral("Cancel"));
        QVERIFY(page->findChild<Progress *>()->isVisible());
        QTRY_COMPARE(act->text(), QStringLiteral("Restart"));
        QVERIFY(labelSaying(page, QStringLiteral("Version 99.0.0 is installed")));
        QVERIFY(!page->findChild<Progress *>()->isVisible());
        QTest::qWait(400);
        QTimer::singleShot(0, act, [act] { App::press(act, {20, 15}); });
        QCOMPARE(QCoreApplication::exec(), MainWindow::kRestart);
    }

    static QLabel *labelSaying(QWidget *in, const QString &text)
    {
        for (QLabel *label : in->findChildren<QLabel *>()) {
            if (label->isVisible() && label->text() == text) {
                return label;
            }
        }
        return nullptr;
    }

    /// Nobody sits and watches a build.
    void updateIsToldOfElsewhere()
    {
        FakeRelease release("echo ::build 30; sleep 0.4; [ -e \"$2/again\" ] || { touch \"$2/again\"; exit 1; }\n");
        App app;
        auto *updater = app.find<Updater>();
        updater->setProgram(release.program());
        auto *page = app.find<SettingsPage>();
        // Asked for in the menu of the tray, it leads to where it can be taken.
        QMetaObject::invokeMethod(app.find<TrayIcon>(), "updateCheckRequested");
        QTRY_VERIFY(page->showsUpdate());
        QVERIFY(buttonSaying(page, QStringLiteral("Update")));
        updater->start(QStringLiteral("99.0.0"));
        app.window->openPlace(Place::Sounds);
        auto *toast = app.find<Toast>();
        QTRY_COMPARE(toast->message(), QStringLiteral("The update did not work"));
        App::press(buttonSaying(toast, QStringLiteral("Show")), {10, 10});
        QTRY_VERIFY(page->showsUpdate());
        QVERIFY(buttonSaying(page, QStringLiteral("Details")));
        QTest::qWait(400);
        App::press(buttonSaying(page, QStringLiteral("Try again")), {10, 10});
        app.window->openPlace(Place::Sounds);
        QTRY_COMPARE(toast->message(), QStringLiteral("Version 99.0.0 is installed"));
        QTimer::singleShot(0, toast, [toast] { App::press(buttonSaying(toast, QStringLiteral("Restart")), {10, 10}); });
        QCOMPARE(QCoreApplication::exec(), MainWindow::kRestart);
    }

    /// What we have not put there we cannot replace, and do not offer to.
    void copyOfUnknownOriginIsOnlyTold()
    {
        FakeRelease release("exit 0");
        App app;
        auto *page = app.find<SettingsPage>();
        app.window->openPlace(Place::Settings);
        page->openSection(SettingsPage::Program);
        QTest::qWait(400);
        App::press(buttonSaying(page, QStringLiteral("Check for updates")), {20, 15});
        QTRY_VERIFY(buttonSaying(page, QStringLiteral("What is new")));
        QVERIFY(!buttonSaying(page, QStringLiteral("Update")));
        QVERIFY(labelSaying(page, QStringLiteral("Bring it up to date the way it was installed")));
    }

    // --- the look ----------------------------------------------------------

    static QImage mark()
    {
        return QApplication::windowIcon().pixmap(QSize(64, 64), 1.0).toImage();
    }
    static void plainLook()
    {
        Theme::set({});
        Theme::setAccent({});
        Theme::setIconColour({});
        Theme::setNuclear(false);
        Theme::apply(*qApp);
    }

    /// The title bar, the task bar, the tray and the window show one mark, in
    /// the accent of the theme or in a colour of its own.
    void iconFollowsTheThemeOrItsOwnColour()
    {
        App app;
        const auto restore = qScopeGuard(&plainLook);
        for (const Look &look : Theme::looks()) {
            Theme::set(QLatin1String(look.id));
            Theme::apply(*qApp);
            QVERIFY(alike(mark().pixelColor(5, 32), look.shines() ? look.from : look.accent, 14));
            QVERIFY(alike(mark().pixelColor(58, 32), look.shines() ? look.to : look.accent, 14));
        }
        Theme::setIconColour(QColor(0x58, 0xB4, 0xFF));
        for (const Look &look : Theme::looks()) {
            Theme::set(QLatin1String(look.id));
            Theme::apply(*qApp);
            QCOMPARE(mark().pixelColor(32, 4).rgb(), qRgb(0x58, 0xB4, 0xFF));
        }
    }

    /// The task bar shows the icon of the installed program, not that of the
    /// window, and went on showing one of long ago.
    void iconReachesTheTaskBar()
    {
        const auto restore = qScopeGuard(&plainLook);
        const QString root = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                           + QStringLiteral("/icons/hicolor/");
        QVERIFY2(!root.startsWith(QStringLiteral("/home/") + qEnvironmentVariable("USER") + QStringLiteral("/.local")),
                 "this would write over the real icon");
        QDir(root).removeRecursively();
        plainLook();
        Icons::publish();
        QVERIFY(!QDir(root).exists()); // the shipped one is right as it is
        Theme::setIconColour(QColor(0xFF, 0x64, 0x64));
        Icons::publishSoon(); // and that aside from the window
        QVERIFY(!QDir(root).exists());
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(root + QStringLiteral("scalable/apps/pipecast.svg")), 5000);
        for (const int size : {16, 48, 256}) {
            const QImage png(root + QStringLiteral("%1x%1/apps/pipecast.png").arg(size));
            QCOMPARE(png.size(), QSize(size, size));
            QCOMPARE(png.pixelColor(size / 2, size / 8).rgb(), qRgb(0xFF, 0x64, 0x64));
        }
        const QString svg = root + QStringLiteral("scalable/apps/pipecast.svg");
        const QDateTime written = QFileInfo(svg).lastModified();
        QTest::qWait(20);
        Icons::publish();
        QCOMPARE(QFileInfo(svg).lastModified(), written); // nothing new, nothing written
        Theme::setNuclear(true);
        Icons::publish();
        QCOMPARE(QFileInfo(svg).lastModified(), written); // that passes
        Theme::setNuclear(false);
        Theme::setIconColour({});
        Icons::publish(); // and back to what it was shipped as
        const auto side = [&root](int x) { return QImage(root + "48x48/apps/pipecast.png").pixelColor(x, 24); };
        QCOMPARE(side(5).rgb(), Theme::usualAccent().rgb());
        QCOMPARE(side(42).rgb(), Theme::usualAccent().rgb());
        // Gold is gold on the desktop as well.
        Theme::set(QStringLiteral("lboard"));
        Icons::publish();
        QVERIFY(alike(side(5), Theme::now().from, 14));
        QVERIFY(alike(side(42), Theme::now().to, 14));
        Theme::setIconColour(Theme::now().from); // one colour, though it is one of those two
        Icons::publish();
        QCOMPARE(side(42).rgb(), side(5).rgb());
    }

    void everyThemeCanBeRead()
    {
        const auto restore = qScopeGuard(&plainLook);
        const auto check = [](const Look &l, const QString &name) {
            const struct { const char *what; double value; double least; } pairs[] = {
                {"text on a tile", Theme::contrast(l.text, l.tile), 7},
                {"text on hover", Theme::contrast(l.text, l.hover), 6},
                {"text in a list", Theme::contrast(l.text, l.popup), 7},
                {"mute on a tile", Theme::contrast(l.mute, l.tile), 4.5},
                {"mute on hover", Theme::contrast(l.mute, l.hover), 4.0},
                {"mute on the ground", Theme::contrast(l.mute, l.ground), 4.5},
                {"mute on the side", Theme::contrast(l.mute, l.side), 4.5},
                {"mute in a list", Theme::contrast(l.mute, l.popup), 4.5},
                {"ink on the accent", Theme::contrast(l.ink, l.accent), 4.5},
                {"ink on one's own", Theme::contrast(l.ownInk, l.own), 7},
                {"ink on the air", Theme::contrast(l.airInk, l.air), 6},
                {"accent on a tile", Theme::contrast(l.accent, l.tile), 2.5},
                {"accent in the timeline", Theme::contrast(l.accent, l.well), 2.5},
            };
            for (const auto &p : pairs) {
                QVERIFY2(p.value >= p.least, qPrintable(QStringLiteral("%1: %2 is %3")
                             .arg(name, QLatin1String(p.what)).arg(p.value)));
            }
            // From one end of a tile to the other.
            for (const QColor &end : {l.from, l.to}) {
                QVERIFY2(!l.shines() || (Theme::contrast(l.ink, end) >= 4.5 && Theme::contrast(end, l.tile) >= 2.5
                                         && Theme::contrast(end, l.well) >= 2.5),
                         qPrintable(QStringLiteral("%1: the light at %2").arg(name, end.name())));
            }
            QVERIFY2(Theme::contrast(l.wave, l.tile) >= 3 && Theme::contrast(l.wave, l.well) >= 3,
                     qPrintable(QStringLiteral("%1: the wave %2").arg(name, l.wave.name())));
            for (const QColor &hue : l.hues) {
                QVERIFY2(Theme::contrast(hue, l.tile) >= 3 && Theme::contrast(hue, l.well) >= 3,
                         qPrintable(QStringLiteral("%1: mark %2").arg(name, hue.name())));
            }
        };
        QList<QColor> accents = ColourRow::offered();
        accents << QColor() << Qt::black << Qt::white << Qt::blue << Qt::yellow << QColor(0x80, 0x80, 0x80);
        for (const Look &look : Theme::looks()) {
            Theme::set(QLatin1String(look.id));
            for (const QColor &accent : std::as_const(accents)) {
                Theme::setAccent(accent); // whatever is picked, it can be seen and written on
                check(Theme::now(), QLatin1String(look.id) + QLatin1Char(' ') + accent.name());
            }
        }
        Theme::setNuclear(true);
        check(Theme::now(), QStringLiteral("nuclear"));
    }

    /// A card of the colour of the buttons on it: "Cancel" was a word with nothing
    /// around it, and in every light theme at that.
    void buttonsOnCardsAreButtons()
    {
        App app;
        const auto restore = qScopeGuard(&plainLook);
        auto *prompt = app.find<KeyPrompt>();
        prompt->ask(QStringLiteral("a sound"), QStringLiteral("Num 3"));
        QTest::qWait(300);
        Button *cancel = nullptr;
        for (Button *b : prompt->findChildren<Button *>()) {
            cancel = b->isVisible() && b->text() == QStringLiteral("Cancel") ? b : cancel;
        }
        QVERIFY(cancel);
        for (const Look &look : Theme::looks()) {
            Theme::set(QLatin1String(look.id));
            Theme::apply(*qApp);
            const QImage shot = seen(app);
            const QPoint inside = cancel->mapTo(app.window.get(), QPoint(7, cancel->height() / 2));
            const QColor ground = shot.pixelColor(inside.x() - 12, inside.y());
            QVERIFY2(alike(ground, look.popup), look.id);
            QVERIFY2(Theme::contrast(shot.pixelColor(inside), ground) > 1.12,
                     qPrintable(QStringLiteral("%1: %2").arg(QLatin1String(look.id))
                                    .arg(Theme::contrast(shot.pixelColor(inside), ground))));
        }
        prompt->dismiss();
    }

    /// The wave had the colour of the category: half of the timeline violet, half
    /// brown. A category is a mark beside a name, and no more than that.
    void categoryColoursNoWaves()
    {
        const auto restore = qScopeGuard(&plainLook);
        App app;
        const QString one = app.file("Memes/one.wav");
        app.window->resize(1300, 760);
        const auto show = [&app](const QString &category) {
            for (QWidget *row : app.find<Sidebar>()->findChildren<QWidget *>()) {
                if (row->isVisible() && row->accessibleName() == category) {
                    App::press(row, {60, 15});
                }
            }
            QTest::qWait(350);
        };
        const auto paint = [&](int hue) {
            app.settings.setCategoryHues({{QStringLiteral("Memes"), hue}});
            Q_EMIT app.find<Sidebar>()->hueChosen(QStringLiteral("Memes"), hue);
            QTest::qWait(350);
            return seen(app);
        };
        const auto differ = [](const QImage &a, const QImage &b, const QRect &where) {
            int count = 0;
            for (int y = where.top(); y <= where.bottom(); ++y) {
                for (int x = where.left(); x <= where.right(); ++x) {
                    count += !alike(a.pixelColor(x, y), b.pixelColor(x, y));
                }
            }
            return count;
        };
        const auto place = [&app](QWidget *w) { return QRect(w->mapTo(app.window.get(), QPoint(0, 0)), w->size()); };

        show(QStringLiteral("Memes"));
        QVERIFY(app.tile(one));
        App::press(app.tile(one), {40, 15});
        QTest::qWait(500);
        QImage red = paint(2);
        QImage green = paint(4);
        // Among its own kind a sound has no mark either.
        for (QWidget *w : std::initializer_list<QWidget *>{app.timeline(), app.tile(one), app.find<SoundPanel>()}) {
            QCOMPARE(differ(red, green, place(w)), 0);
        }
        QVERIFY(differ(red, green, place(app.find<Sidebar>())) > 40);

        // Side by side with others it has the square of its category, and nothing else.
        show(QStringLiteral("All sounds"));
        red = paint(2);
        green = paint(4);
        const QRect tile = place(app.tile(one));
        const int mark = differ(red, green, tile);
        QVERIFY2(mark > 40 && mark <= 100, qPrintable(QString::number(mark)));
        QCOMPARE(differ(red, green, tile), differ(red, green, QRect(tile.left() + 12, tile.top() + 12, 14, 14)));

        // It is a relative of whatever accent there is.
        for (const char *accent : {"#FF6464", "#58B4FF"}) {
            Theme::set(QStringLiteral("graphite"));
            Theme::setAccent(QColor(QLatin1String(accent)));
            const int far = std::abs(Theme::now().wave.hslHue() - Theme::now().accent.hslHue());
            QVERIFY2(std::min(far, 360 - far) < 25, accent);
        }
    }

    /// What is filled with the accent of such a theme passes from one colour into
    /// another; in the others it is plain, and so is what one hears alone.
    void lightPassesAcrossTheAccent()
    {
        const auto restore = qScopeGuard(&plainLook);
        const auto ends = [](SoundTile::Playing playing) {
            SoundTile tile;
            tile.setItem({QStringLiteral("x"), QStringLiteral(" "), 1000, {}, {}});
            tile.resize(230, 86);
            tile.setPlaying(playing, 0);
            QTest::qWait(500); // it is alight
            const QImage shot = tile.grab().toImage();
            return std::pair(shot.pixelColor(5, 60), shot.pixelColor(224, 60));
        };
        int shining = 0;
        for (const char *id : {"lboard", "neon", "blurple", "pine", "day"}) {
            Theme::set(QLatin1String(id));
            Theme::apply(*qApp);
            const Look &l = Theme::now();
            const auto all = ends(SoundTile::Playing::ForAll);
            QVERIFY2(alike(all.first, l.shines() ? l.from : l.accent, 12), id);
            QVERIFY2(alike(all.second, l.shines() ? l.to : l.accent, 12), id);
            const auto mine = ends(SoundTile::Playing::ForMe);
            QVERIFY2(alike(mine.first, l.own) && alike(mine.second, l.own), id);
            shining += l.shines();
        }
        QCOMPARE(shining, 2);
        // In a colour of one's own the light plays as well, and is not that of the theme.
        Theme::set(QStringLiteral("lboard"));
        Theme::setAccent(QColor(0xFF, 0x72, 0xB0));
        QVERIFY(Theme::now().shines() && !alike(Theme::now().from, Theme::now().to, 40));
        QVERIFY(Theme::now().from.hslHue() > 300 && Theme::now().to.hslHue() > 300);
        Theme::setNuclear(true);
        QVERIFY(!Theme::now().shines());
    }

    /// Two themes that look the same are one theme. The grounds or the accents
    /// of any two are far apart to the eye.
    void themesDifferFromOneAnother()
    {
        const auto apart = [](const QColor &a, const QColor &b) {
            return std::abs(a.red() - b.red()) + std::abs(a.green() - b.green()) + std::abs(a.blue() - b.blue());
        };
        const QList<Look> &looks = Theme::looks();
        QVERIFY(looks.size() >= 10);
        for (int i = 0; i < looks.size(); ++i) {
            for (int j = i + 1; j < looks.size(); ++j) {
                const int far = apart(looks[i].tile, looks[j].tile) + apart(looks[i].side, looks[j].side)
                              + apart(looks[i].accent, looks[j].accent);
                QVERIFY2(far > 110, qPrintable(QStringLiteral("%1 and %2: %3").arg(QLatin1String(looks[i].id),
                                                   QLatin1String(looks[j].id)).arg(far)));
            }
        }
    }

    /// The line under the mouse was filled with the accent and its words stayed
    /// light: "English" could not be read.
    void listsCanBeReadInEveryTheme()
    {
        const auto restore = qScopeGuard(&plainLook);
        for (const Look &look : Theme::looks()) {
            Theme::set(QLatin1String(look.id));
            Theme::apply(*qApp);
            Choice box(QStringLiteral("x"));
            box.addItems({"As in the system", "English", "Russian"});
            box.resize(220, 38);
            box.show();
            box.showPopup();
            QAbstractItemView *view = box.view();
            view->setCurrentIndex(box.model()->index(1, 0));
            QTest::qWait(20);
            for (int line = 0; line < 3; ++line) {
                // The words are what is different when there are none. The most
                // contrasting spot of the line will not do: that is its edge.
                const auto shot = [&] {
                    return view->viewport()->grab(view->visualRect(box.model()->index(line, 0))).toImage();
                };
                const QImage with = shot();
                const QString words = box.itemText(line);
                box.setItemText(line, QStringLiteral(" "));
                const QImage without = shot();
                box.setItemText(line, words);
                double best = 0;
                for (int y = 0; y < with.height(); ++y) {
                    for (int x = 0; x < with.width(); ++x) {
                        if (with.pixel(x, y) != without.pixel(x, y)) {
                            best = std::max(best, Theme::contrast(with.pixelColor(x, y), without.pixelColor(x, y)));
                        }
                    }
                }
                QVERIFY2(best > 6, qPrintable(QStringLiteral("%1, line %2: %3").arg(QLatin1String(look.id)).arg(line).arg(best)));
            }
            box.hidePopup();
        }
    }

    /// The last of the dark ones stood in a line all by itself.
    void themesStandInTwoLines()
    {
        App app;
        app.window->openPlace(Place::Settings);
        auto *page = app.find<SettingsPage>();
        page->openSection(SettingsPage::Looks);
        for (const int width : {1100, 1200, 1920}) {
            app.window->resize(width, 760);
            QTest::qWait(50);
            QMap<int, int> lines;
            for (QAbstractButton *b : page->findChildren<QAbstractButton *>()) {
                if (b->isVisible() && b->width() == 64) {
                    ++lines[b->mapTo(page, QPoint(0, 0)).y()];
                }
            }
            const int all = int(Theme::looks().size());
            QCOMPARE(lines.values(), QList<int>({(all + 1) / 2, all / 2}));
        }
        // Where whole lines have no room they follow one another. Broken in the
        // middle as well, three lines had become four, two of them nearly empty.
        auto *row = page->findChild<ThemeRow *>();
        QWidget narrow;
        row->setParent(&narrow);
        narrow.resize(400, 600);
        narrow.show();
        row->setGeometry(0, 0, 5 * 64 + 4 * 6 + 20, 10);
        QMap<int, int> lines;
        for (QAbstractButton *b : row->findChildren<QAbstractButton *>()) {
            ++lines[b->y()];
        }
        QCOMPARE(lines.values(), QList<int>({5, 5, 5}));
    }

    // --- the settings ------------------------------------------------------

    void settingsCoverTheWindowAndClose()
    {
        App app;
        auto *page = app.find<SettingsPage>();
        app.window->openPlace(Place::Speech);
        app.window->openPlace(Place::Settings);
        QCoreApplication::processEvents();
        QVERIFY(page->isVisible());
        QVERIFY(!app.find<Sidebar>()->isVisible());
        QVERIFY(!app.timeline()->isVisible());
        QVERIFY(app.find<PlayerBar>()->isVisible()); // what is playing can still be stopped
        for (const char *name : {"Sounds", "Microphone", "Keys", "Look", "Program"}) {
            QWidget *section = named(page, QLatin1String(name));
            QVERIFY2(section, name);
            App::press(section, section->rect().center());
        }
        QVERIFY(named(page, "Language"));
        // Esc leaves, to where one came from, and stops nothing on the way.
        app.player()->play(app.file("long.wav"));
        QTest::keyClick(app.window.get(), Qt::Key_Escape);
        QVERIFY(!page->isVisible());
        QVERIFY(app.find<SpeechPage>()->isVisible());
        QVERIFY(app.player()->isPlaying());
        app.window->openPlace(Place::Settings);
        QWidget *cross = named(page, "Close the settings (Esc)");
        QVERIFY(cross);
        App::press(cross, cross->rect().center());
        QVERIFY(app.find<SpeechPage>()->isVisible());
        // In a narrow window the sections are a list.
        app.window->resize(430, 620);
        app.window->openPlace(Place::Settings);
        QTest::qWait(30);
        auto *sections = qobject_cast<Choice *>(named(page, "Section of the settings"));
        QVERIFY(sections);
        sections->setCurrentIndex(3);
        Q_EMIT sections->activated(3);
        QVERIFY(named(page, "Accent colour"));
    }

    /// Everything below the preview used to jump at every change of the view.
    void choosingTheViewMovesNothing()
    {
        App app;
        auto *page = app.find<SettingsPage>();
        app.window->openPlace(Place::Settings);
        page->openSection(SettingsPage::Looks);
        QTest::qWait(30);
        QWidget *view = named(page, "Show the sounds as");
        QVERIFY(view);
        const QPoint before = view->mapToGlobal(QPoint(0, 0));
        for (const int x : {view->width() - 20, 20, view->width() - 20}) {
            App::press(view, {x, 18});
            // Nor do the three samples pass through each other on the way.
            for (int i = 0; i < 4; ++i) {
                const QList<SoundTile *> samples = page->findChildren<SoundTile *>();
                QCOMPARE(samples.size(), 3);
                for (int k = 0; k < 3; ++k) {
                    QVERIFY(!samples.at(k)->geometry().intersects(samples.at((k + 1) % 3)->geometry()));
                }
                QTest::qWait(25);
            }
            QTest::qWait(300);
            QCOMPARE(view->mapToGlobal(QPoint(0, 0)), before);
        }
        QCOMPARE(app.settings.soundView(), QStringLiteral("rows"));
        app.settings.setSoundView(QStringLiteral("tiles"));
    }

    /// While it is checking the button says so in a shorter word, and it used to
    /// shrink away from under the mouse.
    void updateButtonKeepsItsWidth()
    {
        FakeRelease release("exit 0");
        release.tag = "v" PIPECAST_VERSION;
        App app;
        auto *page = app.find<SettingsPage>();
        app.window->openPlace(Place::Settings);
        page->openSection(SettingsPage::Program);
        QTest::qWait(30);
        const auto at = [page] {
            for (QAbstractButton *b : page->findChildren<QAbstractButton *>()) {
                if (b->isVisible() && (b->text() == QStringLiteral("Check for updates") || b->text() == QStringLiteral("Checking…"))) {
                    return QRect(b->mapToGlobal(QPoint(0, 0)), b->size());
                }
            }
            return QRect();
        };
        const QRect before = at();
        QVERIFY(before.isValid());
        for (int round = 0; round < 2; ++round) {
            QTest::qWait(400);
            App::press(buttonSaying(page, QStringLiteral("Check for updates")), {10, 10});
            QVERIFY(buttonSaying(page, QStringLiteral("Checking…")));
            QCOMPARE(at(), before);
            QTRY_VERIFY(buttonSaying(page, QStringLiteral("Check for updates")));
            QCOMPARE(at(), before);
        }
        QCOMPARE(app.find<Toast>()->message(), QStringLiteral("Version " PIPECAST_VERSION " is the latest one"));
    }

    // --- one look giving way to another ------------------------------------

    static int waves(const App &app)
    {
        int count = 0;
        for (QWidget *w : app.window->centralWidget()->findChildren<QWidget *>(Qt::FindDirectChildrenOnly)) {
            count += w->isVisible() && dynamic_cast<Blast *>(w) != nullptr;
        }
        return count;
    }
    static QImage seen(const App &app) { return app.window->grab().toImage(); }
    static bool alike(const QColor &a, const QColor &b, int by = 6)
    {
        return std::abs(a.red() - b.red()) <= by && std::abs(a.green() - b.green()) <= by && std::abs(a.blue() - b.blue()) <= by;
    }
    /// The words in the labels, as they are to be seen in this picture.
    static QList<QImage> wordsIn(QWidget *page, const App &app, const QImage &picture)
    {
        QList<QImage> all;
        for (QLabel *label : page->findChildren<QLabel *>()) {
            const QRect where(label->mapTo(app.window.get(), QPoint(0, 0)), label->size());
            if (label->isVisible() && !label->text().isEmpty() && where.bottom() < 560) {
                all << picture.copy(where);
            }
        }
        return all;
    }
    /// Whether this point of the window has this colour already under the wave,
    /// and not only once the wave is gone.
    static bool turnsUnderTheWave(const App &app, const QPoint &at, const QColor &colour, int by = 6)
    {
        while (waves(app) > 0) {
            if (alike(seen(app).pixelColor(at), colour, by)) {
                return true;
            }
            QTest::qWait(8);
        }
        return false;
    }

    /// Every new wave photographed the one before it. After a few themes in a
    /// row the window was full of rings and showed none of them.
    void themesCanBeTriedInARow()
    {
        App app;
        const auto restore = qScopeGuard(&plainLook);
        auto *page = app.find<SettingsPage>();
        app.window->openPlace(Place::Settings);
        page->openSection(SettingsPage::Looks);
        QTest::qWait(300);
        for (const char *name : {"Night", "Peach", "Cherry", "Mint"}) {
            QWidget *swatch = named(page, QLatin1String(name));
            QVERIFY2(swatch, name);
            App::press(swatch, swatch->rect().center());
            QCOMPARE(waves(app), 1);
            // Beside the swatch, where there is nothing but the ground.
            const QPoint beside = swatch->mapTo(app.window.get(), QPoint(-4, swatch->height() / 2));
            QVERIFY2(turnsUnderTheWave(app, beside, Theme::now().ground), name);
            QCOMPARE(waves(app), 1);
        }
        QTRY_COMPARE(waves(app), 0);
        // What the wave uncovers is what is there when it has gone, every word of
        // it. The new ground used to come with the words of the old theme on it.
        for (const char *name : {"Peach", "Night"}) {
            App::press(named(page, QLatin1String(name)), {30, 30});
            QImage last;
            while (waves(app) > 0) {
                last = seen(app);
                QTest::qWait(4);
            }
            const QList<QImage> uncovered = wordsIn(page, app, last);
            const QList<QImage> there = wordsIn(page, app, seen(app));
            QVERIFY(there.size() > 4);
            for (int i = 0; i < there.size(); ++i) {
                int differ = 0;
                for (int y = 0; y < there.at(i).height(); ++y) {
                    for (int x = 0; x < there.at(i).width(); ++x) {
                        differ += !alike(uncovered.at(i).pixelColor(x, y), there.at(i).pixelColor(x, y), 24);
                    }
                }
                QVERIFY2(differ < 12, qPrintable(QStringLiteral("%1, label %2: %3 pixels").arg(QLatin1String(name)).arg(i).arg(differ)));
            }
        }
    }

    /// An accent and the colour of the icon simply change. They used to come with a
    /// wave over the whole window, and a quick hand had to wait for all of them.
    void coloursChangeWithoutAWave()
    {
        App app;
        const auto restore = qScopeGuard([&] {
            app.settings.setAccent({});
            app.settings.setIconColour({});
            plainLook();
        });
        auto *page = app.find<SettingsPage>();
        app.window->openPlace(Place::Settings);
        page->openSection(SettingsPage::Looks);
        QTest::qWait(300);
        Desktop desktop;
        const auto rows = page->findChildren<ColourRow *>();
        QCOMPARE(rows.size(), 2);
        QElapsedTimer clock;
        clock.start();
        int presses = 0;
        for (int round = 0; round < 5; ++round) {
            for (ColourRow *row : rows) {
                for (const QColor &colour : ColourRow::offered()) {
                    QWidget *dot = named(row, colour.name());
                    App::press(dot, dot->rect().center());
                    App::press(dot, dot->rect().center()); // the same again is nothing at all
                    QCOMPARE(waves(app), 0);
                    QCOMPARE(row == rows.first() ? Theme::chosenAccent() : Theme::chosenIconColour(), colour);
                    QCoreApplication::processEvents(); // and it is drawn
                    presses += 2;
                }
            }
        }
        // A tenth of a second each it was, in a quicker build than this one.
        const qint64 each = clock.elapsed() / presses;
        QVERIFY2(each < 40, qPrintable(QStringLiteral("%1 presses, %2 ms each").arg(presses).arg(each)));
        // Whatever other programs draw has caught up with the last of them.
        QTRY_VERIFY(desktop.shown.contains(Theme::now().accent.name().mid(1)));
        QTRY_COMPARE(app.window->windowIcon().pixmap(64).toImage().pixelColor(32, 4), Theme::iconColour());
        // A wave that is still passing does not go on over a colour chosen in it.
        QWidget *peach = named(page, "Peach");
        App::press(peach, peach->rect().center());
        QCOMPARE(waves(app), 1);
        QWidget *dot = named(rows.first(), "#58b4ff");
        App::press(dot, dot->rect().center());
        QCOMPARE(waves(app), 0);
    }

    /// Pressed as fast as a machine can press. The window keeps up, shows a few of
    /// them and ends with the last one, at once and not when it has gone through
    /// all of them.
    void hammeredThemesDoNotPileUp()
    {
        App app;
        const auto restore = qScopeGuard([&] { app.settings.setTheme({}); plainLook(); });
        auto *page = app.find<SettingsPage>();
        app.window->openPlace(Place::Settings);
        page->openSection(SettingsPage::Looks);
        QTest::qWait(300);
        int looks = 0;
        connect(Theme::notifier(), &Theme::Notifier::changed, page, [&looks] { ++looks; });
        const QStringList names{"Night", "Peach", "Cherry", "Mint", "Black", "Day", "Plum"};
        QElapsedTimer clock;
        clock.start();
        for (int i = 0; i < 140; ++i) {
            QWidget *swatch = named(page, names.at(i % names.size()));
            App::press(swatch, swatch->rect().center());
            QVERIFY(waves(app) <= 1);
            QTest::qWait(4);
        }
        const qint64 took = clock.elapsed();
        QCOMPARE(app.settings.theme(), QStringLiteral("plum")); // the last of them
        QVERIFY2(looks >= 2 && looks <= took / 160 + 2, qPrintable(QStringLiteral("%1 looks in %2 ms").arg(looks).arg(took)));
        QTRY_COMPARE_WITH_TIMEOUT(Theme::currentId(), QStringLiteral("plum"), 400);
        QTRY_COMPARE(waves(app), 0);
        // The overdrive too: the sound follows every press, the eyes the last.
        QAbstractButton *six = button(app.find<PlayerBar>(), "Everything six times louder");
        for (int i = 0; i < 41; ++i) {
            six->click();
            QCOMPARE(app.player()->boost(), i % 2 == 0);
            QVERIFY(waves(app) <= 1);
        }
        QTRY_VERIFY(Theme::nuclear());
        QTRY_COMPARE(waves(app), 0);
        six->click();
        QTRY_VERIFY(!Theme::nuclear());
        QCOMPARE(Theme::currentId(), QStringLiteral("plum"));
    }

    /// The sheet of the ready-made controls is handed out once, and after that only
    /// the palette changes. A window that has been through a few themes has to look
    /// like one that was opened in the last of them.
    void changedThemeLooksLikeAFreshOne()
    {
        const auto restore = qScopeGuard(&plainLook);
        const auto pictures = [](App &app) {
            QList<QImage> all;
            app.window->openPlace(Place::Settings);
            auto *page = app.find<SettingsPage>();
            for (const int section : {SettingsPage::Microphone, SettingsPage::Keys, SettingsPage::Looks, SettingsPage::Program}) {
                page->openSection(section);
                QTest::qWait(320);
                all << app.window->grab().toImage();
            }
            app.window->openPlace(Place::Speech);
            QTest::qWait(320);
            app.window->setFocus();
            all << app.window->grab().toImage();
            QLineEdit field(QStringLiteral("words"));
            field.resize(200, 40);
            QMenu menu;
            menu.addAction(QStringLiteral("one"));
            menu.addSeparator();
            menu.addAction(QStringLiteral("two"))->setEnabled(false);
            all << field.grab().toImage() << menu.grab().toImage();
            return all;
        };
        for (const char *id : {"Mint", "Cherry"}) {
            QList<QImage> changed;
            {
                App app;
                (void)pictures(app); // everything has been on the screen in the old look
                app.window->openPlace(Place::Settings);
                app.find<SettingsPage>()->openSection(SettingsPage::Looks);
                for (const char *through : {"Peach", "Night", id}) {
                    QWidget *swatch = named(app.find<SettingsPage>(), QLatin1String(through));
                    App::press(swatch, swatch->rect().center());
                    QTRY_COMPARE(waves(app), 0);
                }
                changed = pictures(app);
                app.settings.setTheme({});
            }
            App fresh;
            const QList<QImage> wanted = pictures(fresh);
            for (int i = 0; i < wanted.size(); ++i) {
                QCOMPARE(changed.at(i).size(), wanted.at(i).size());
                int differ = 0;
                for (int y = 0; y < wanted.at(i).height(); ++y) {
                    for (int x = 0; x < wanted.at(i).width(); ++x) {
                        differ += !alike(changed.at(i).pixelColor(x, y), wanted.at(i).pixelColor(x, y), 3);
                    }
                }
                if (differ >= 60 && qEnvironmentVariableIsSet("PIPECAST_PICTURES")) {
                    changed.at(i).save(qEnvironmentVariable("PIPECAST_PICTURES") + QStringLiteral("/changed.png"));
                    wanted.at(i).save(qEnvironmentVariable("PIPECAST_PICTURES") + QStringLiteral("/fresh.png"));
                }
                QVERIFY2(differ < 60, qPrintable(QStringLiteral("%1, picture %2: %3 pixels").arg(QLatin1String(id)).arg(i).arg(differ)));
            }
            plainLook();
        }
    }

    /// Everything moves with the frames of the monitor, and with nothing moving
    /// nobody asks for frames.
    void nothingAsksForFramesAtRest()
    {
        App app;
        QTest::qWait(700);
        QTRY_VERIFY(Frames::pace().isResting());
        QTest::qWait(300);
        QVERIFY(Frames::pace().isResting());
        int steps = 0;
        Frames::pace().every(app.window.get(), [&steps] { return ++steps < 15; });
        Frames::pace().every(app.window.get(), [&steps] { steps += 1000; return true; }); // one owner, one step
        QElapsedTimer clock;
        clock.start();
        QTRY_COMPARE(steps, 15);
        QVERIFY2(clock.elapsed() > 150 && clock.elapsed() < 600, qPrintable(QString::number(clock.elapsed())));
        QTRY_VERIFY(Frames::pace().isResting());
        // With no window to be seen what has set out arrives all the same.
        app.window->hide();
        steps = 0;
        Frames::pace().every(app.window.get(), [&steps] { return ++steps < 4; });
        QTRY_COMPARE(steps, 4);
        QTRY_VERIFY(Frames::pace().isResting());
    }

    /// The picture that dissolves had been taken without the ground under it: at
    /// every change of section a darker rectangle flashed up.
    void sectionsChangeWithoutAFlash()
    {
        App app;
        auto *page = app.find<SettingsPage>();
        app.window->openPlace(Place::Settings);
        QTest::qWait(300);
        QWidget *stack = nullptr;
        for (QWidget *w : page->findChildren<QWidget *>()) {
            stack = dynamic_cast<PageStack *>(w) ? w : stack;
        }
        QVERIFY(stack);
        const QRect where(stack->mapTo(app.window.get(), QPoint(0, 0)), stack->size());
        const QPoint corner = where.bottomRight() - QPoint(6, 6);
        QColor ground;
        for (const int section : {SettingsPage::Keys, SettingsPage::Looks, SettingsPage::Program}) {
            const QImage before = seen(app).copy(where);
            if (!ground.isValid()) {
                ground = seen(app).pixelColor(corner);
            }
            page->openSection(section);
            QCOMPARE(seen(app).copy(where), before); // it begins with what was there
            for (int i = 0; i < 4; ++i) {
                QCOMPARE(seen(app).pixelColor(corner), ground);
                // One at a time: what is left of the page before the last one
                // would be a ghost over the new one.
                int pictures = 0;
                for (QWidget *w : page->findChildren<QWidget *>()) {
                    pictures += w->isVisible() && dynamic_cast<Dissolve *>(w) != nullptr;
                }
                QVERIFY(pictures <= 1);
                QTest::qWait(10);
            }
        }
    }

    /// The title bar belongs to the desktop, and all we can choose is the moment
    /// when it changes. It used to change first, over a window that had not.
    void titleBarChangesWithTheWave()
    {
        App app;
        const auto restore = qScopeGuard(&plainLook);
        auto *page = app.find<SettingsPage>();
        app.window->openPlace(Place::Settings);
        page->openSection(SettingsPage::Looks);
        QTest::qWait(300);
        Desktop desktop;
        QString before = desktop.shown;
        QVERIFY(QFile::exists(before));
        for (const char *name : {"Night", "Peach"}) {
            QWidget *swatch = named(page, QLatin1String(name));
            App::press(swatch, swatch->rect().center());
            QCOMPARE(desktop.shown, before);
            while (desktop.shown == before && waves(app) > 0) {
                QTest::qWait(5);
            }
            QVERIFY2(waves(app) == 1, name);
            QVERIFY2(desktop.shown.contains(QLatin1String(name), Qt::CaseInsensitive), qPrintable(desktop.shown));
            QVERIFY(QFile::exists(desktop.shown));
            QVERIFY(QFile::exists(before)); // the desktop may still be reading it
            before = desktop.shown;
            QTRY_COMPARE(waves(app), 0);
        }
        // A second theme chosen before the first one has arrived: the title bar
        // goes from the old look to the last one, and with the last wave.
        QWidget *swatch = named(page, "Night");
        App::press(swatch, swatch->rect().center());
        App::press(named(page, "Mint"), {20, 20});
        QCOMPARE(desktop.shown, before);
        QTRY_COMPARE(waves(app), 0);
        QVERIFY(desktop.shown.contains(QStringLiteral("mint")));
        QVERIFY(QDir(QFileInfo(desktop.shown).path()).entryList({QStringLiteral("*.colors")}).size() <= 2); // they do not pile up
        // And the overdrive, there and back.
        QAbstractButton *six = button(app.find<PlayerBar>(), "Everything six times louder");
        six->click();
        QTRY_COMPARE(waves(app), 0);
        QVERIFY(!desktop.shown.contains(QStringLiteral("mint")));
        six->click();
        QTRY_COMPARE(waves(app), 0);
        QVERIFY(desktop.shown.contains(QStringLiteral("mint")));
    }

    /// The window under the wave is the window as it will be. The button of the
    /// overdrive was caught half way to its colour and jumped to it in the end.
    void waveShowsWhatWillBeThere()
    {
        App app;
        const auto restore = qScopeGuard(&plainLook);
        app.window->resize(1500, 820);
        QTest::qWait(300);
        auto *bar = app.find<PlayerBar>();
        QAbstractButton *six = button(bar, "Everything six times louder");
        const QPoint edge = six->mapTo(app.window.get(), QPoint(six->width() - 6, six->height() / 2));
        six->click();
        QCOMPARE(waves(app), 1);
        QVERIFY(turnsUnderTheWave(app, edge, Theme::now().accent, 30));
        QTRY_COMPARE(waves(app), 0);
        six->click();
        QVERIFY(turnsUnderTheWave(app, edge, Theme::now().tile, 30) || alike(seen(app).pixelColor(edge), Theme::now().tile, 30));

        // What moves by itself goes on under it. It stood still until the end.
        Equalizer *lamps = bar->lamps();
        QVERIFY(lamps->isVisible());
        QTRY_COMPARE(waves(app), 0);
        six->click();
        const QRect strip(lamps->mapTo(app.window.get(), QPoint(0, 0)), lamps->size());
        QTest::qWait(700); // the fire has passed over it
        QCOMPARE(waves(app), 1);
        std::vector<float> loud(Spectrum::kFrames);
        for (size_t i = 0; i < loud.size(); ++i) {
            loud[i] = float(0.8 * std::sin(double(i) * 0.05));
        }
        const auto bright = [&] {
            const QImage picture = seen(app).copy(strip);
            int count = 0;
            for (int y = 0; y < picture.height(); ++y) {
                for (int x = 0; x < picture.width(); ++x) {
                    count += picture.pixelColor(x, y).lightness() > 110;
                }
            }
            return count;
        };
        const int dark = bright();
        for (int i = 0; i < 12; ++i) {
            lamps->feed(loud.data());
        }
        const int lit = bright();
        QCOMPARE(waves(app), 1);
        QVERIFY2(lit > dark + 60, qPrintable(QStringLiteral("%1 → %2").arg(dark).arg(lit)));
        // As many as there are when it is over: one wall in two places.
        QTRY_COMPARE(waves(app), 0);
        QVERIFY(std::abs(bright() - lit) < lit / 5);
    }

    /// In a wide window the middle of the bar was empty. A narrow one has none, and
    /// stretching the window does not put the lamps out.
    void lampsAreInTheMiddleOfAWideBar()
    {
        App app;
        app.settings.setSingleSoundMode(false);
        auto *bar = app.find<PlayerBar>();
        Equalizer *lamps = bar->lamps();
        QVERIFY(!lamps->isVisible());
        app.window->resize(1600, 820);
        QTest::qWait(30);
        QVERIFY(lamps->isVisible() && lamps->width() > 500);
        std::vector<float> hum(Spectrum::kFrames);
        for (size_t i = 0; i < hum.size(); ++i) {
            hum[i] = float(0.7 * std::sin(double(i) * 0.02) + 0.2 * std::sin(double(i) * 0.4));
        }
        const auto brightest = [lamps] {
            float best = 0;
            for (int i = 0; i < lamps->columns(); ++i) {
                best = std::max(best, lamps->levelOf(i));
            }
            return best;
        };
        for (int i = 0; i < 12; ++i) {
            lamps->feed(hum.data());
        }
        const float lit = brightest();
        QVERIFY(lit > 0.5f);
        const int wide = lamps->width();
        app.window->resize(1500, 820);
        QVERIFY(lamps->isVisible() && lamps->width() < wide);
        QVERIFY2(brightest() > lit * 0.7f, qPrintable(QString::number(brightest())));
        app.window->resize(880, 700);
        QTest::qWait(30);
        QVERIFY(!lamps->isVisible());
    }

    /// The switch, the file behind it, and the system settings, which change the
    /// file without asking us.
    void startsWithTheSessionWhenAsked()
    {
        QFile::remove(Autostart::filePath());
        App app;
        auto *page = app.find<SettingsPage>();
        app.window->openPlace(Place::Settings);
        page->openSection(SettingsPage::Program);
        QCoreApplication::processEvents();
        auto *autostart = qobject_cast<Switch *>(named(page, "Start together with the system"));
        QVERIFY(autostart && !autostart->isChecked());
        autostart->click();
        QVERIFY(Autostart::isOn());
        QFile entry(Autostart::filePath());
        QVERIFY(entry.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(entry.readAll());
        entry.close();
        QVERIFY2(text.contains(Autostart::quoted(QCoreApplication::applicationFilePath()) + QStringLiteral(" --tray\n")),
                 qPrintable(text));
        // Switched off in the settings of the desktop.
        QVERIFY(entry.open(QIODevice::Append));
        entry.write("Hidden=true\n");
        entry.close();
        QVERIFY(!Autostart::isOn());
        app.window->openPlace(Place::Sounds);
        app.window->openPlace(Place::Settings);
        QVERIFY(!autostart->isChecked());
        autostart->click();
        QVERIFY(Autostart::isOn());
        autostart->click();
        QVERIFY(!QFile::exists(Autostart::filePath()));

        // It names a copy that has been taken away since. Another one, still
        // there, is left alone: it is not for us to choose between them.
        const auto pointAt = [](const QString &program) {
            QFile file(Autostart::filePath());
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(QStringLiteral("[Desktop Entry]\nType=Application\nExec=%1 --tray\nTryExec=%1\n").arg(program).toUtf8());
        };
        const auto names = [](const QString &program) {
            QFile file(Autostart::filePath());
            return file.open(QIODevice::ReadOnly) && file.readAll().contains(program.toUtf8());
        };
        pointAt(QStringLiteral("/bin/sh"));
        Autostart::repair();
        QVERIFY(names(QStringLiteral("/bin/sh")));
        pointAt(QStringLiteral("/nowhere/pipecast"));
        Autostart::repair();
        QVERIFY(names(QCoreApplication::applicationFilePath()));
        QFile::remove(Autostart::filePath());
        Autostart::repair();
        QVERIFY(!QFile::exists(Autostart::filePath())); // not asked for, not made
        QCOMPARE(Autostart::quoted(QStringLiteral("/a b/$c 100%")), QStringLiteral("\"/a b/\\\\$c 100%%\""));
    }

    /// Without a window: the keys have to work all the same.
    void worksWithoutAWindow()
    {
        if (!qEnvironmentVariableIsSet("PIPECAST_HOTKEYD_SOCKET")) {
            QSKIP("needs tests/with-private-pipewire.sh");
        }
        FakeKeyService keys;
        QTemporaryDir dir;
        writeWav(dir.filePath("long.wav"), 3000);
        Settings settings;
        settings.setHotkeyBindings({{QLatin1String(kSoundActionPrefix) + dir.filePath("long.wav"), "77"}, {"stop-all", "82"}});
        SoundLibrary library;
        library.setRootPath(dir.path());
        DecodeManager decoder{64u << 20};
        PipeWireGraph graph;
        VirtualMic mic{&graph};
        AudioEngine engine;
        MainWindow window(&settings, &library, &engine, &decoder, &mic, &graph);
        window.startInTray();
        QTRY_VERIFY(!keys.heard.isEmpty());
        QTest::qWait(150);
        QVERIFY(!window.isVisible());
        keys.say("DOWN 77 0 1");
        QTRY_VERIFY(window.player()->isPlaying());
        QVERIFY(!window.isVisible());
        keys.say("DOWN 82 0 1");
        QTRY_VERIFY(!window.player()->isPlaying());
        window.reveal();
        QVERIFY(window.isVisible());
    }

    void accentAndIconAreChosenApart()
    {
        App app;
        const auto restore = qScopeGuard([&] {
            app.settings.setAccent({});
            app.settings.setIconColour({});
            app.settings.setTheme({});
            plainLook();
        });
        auto *page = app.find<SettingsPage>();
        app.window->openPlace(Place::Settings);
        page->openSection(SettingsPage::Looks);
        QCoreApplication::processEvents();
        const auto choose = [&](const char *row, const QString &colour) {
            QWidget *dot = named(named(page, QLatin1String(row)), colour);
            QVERIFY2(dot, row);
            App::press(dot, dot->rect().center());
        };
        choose("Accent colour", "#58b4ff");
        QCOMPARE(app.settings.accent(), QStringLiteral("#58b4ff"));
        QCOMPARE(Theme::now().accent.name(), QStringLiteral("#58b4ff"));
        QCOMPARE(Theme::iconColour().name(), QStringLiteral("#58b4ff")); // it goes along…
        choose("Colour of the icon", "#ff72b0");
        QCOMPARE(app.settings.iconColour(), QStringLiteral("#ff72b0"));
        QCOMPARE(Theme::iconColour().name(), QStringLiteral("#ff72b0")); // …until it has its own
        QCOMPARE(Theme::now().accent.name(), QStringLiteral("#58b4ff"));
        QWidget *cherry = named(page, "Cherry");
        QVERIFY(cherry);
        App::press(cherry, {30, 30});
        QCOMPARE(app.settings.theme(), QStringLiteral("cherry"));
        QCOMPARE(Theme::currentId(), QStringLiteral("cherry"));
        QCOMPARE(Theme::chosenAccent().name(), QStringLiteral("#58b4ff")); // one's own stays
        choose("Accent colour", "The one of the theme");
        QVERIFY(app.settings.accent().isEmpty());
        QCOMPARE(Theme::now().accent, Theme::chosen().accent);

        // Any colour at all. While it is being dragged it is shown, and written
        // down once it has been let go.
        QTimer::singleShot(120, qApp, [&] {
            QWidget *menu = QApplication::activePopupWidget();
            QVERIFY(menu);
            auto *picker = menu->findChild<ColourPicker *>();
            QVERIFY(picker);
            App::send(picker, QEvent::MouseButtonPress, {240, 20}, Qt::LeftButton, Qt::LeftButton);
            QVERIFY(app.settings.accent().isEmpty());
            QVERIFY(Theme::chosenAccent().isValid());
            App::send(picker, QEvent::MouseButtonRelease, {240, 20}, Qt::LeftButton, Qt::NoButton);
            QCOMPARE(app.settings.accent(), Theme::chosenAccent().name());
            auto *number = picker->findChild<QLineEdit *>();
            number->selectAll();
            QTest::keyClicks(number, QStringLiteral("#12ab34"));
            menu->close();
        });
        choose("Accent colour", "Any other colour…");
        QCOMPARE(app.settings.accent(), QStringLiteral("#12ab34"));
    }

    // --- the wide window ---------------------------------------------------

    /// Everything about a sound, and nothing of it twice.
    void wideWindowHasAPanel()
    {
        App app;
        auto *panel = app.find<SoundPanel>();
        auto *bar = app.find<PlayerBar>();
        const QString path = app.file("short.wav");
        App::press(app.tile(path), {40, 40});
        QVERIFY(!panel->isVisible());
        QVERIFY(bar->showsVolume());
        app.window->resize(1500, 820);
        QTest::qWait(30);
        QVERIFY(panel->isVisible());
        QVERIFY(!bar->showsVolume()); // one volume of one sound
        QCOMPARE(panel->shown().title, QStringLiteral("short"));

        panel->findChild<Slider *>()->setValue(60);
        QCOMPARE(app.library.find(path)->gain(), 0.6f);
        app.settings.setHotkeyBindings({{QLatin1String(kSoundActionPrefix) + path, "77"}});
        QCOMPARE(panel->shown().key, QStringLiteral("Num 6"));
        named(panel, "Take the key away")->setFocus();
        App::press(named(panel, "Take the key away"), {17, 17});
        QVERIFY(app.settings.hotkeyBindings().isEmpty());

        // Its name is written over where it stands.
        QTest::keyClick(app.window.get(), Qt::Key_F2);
        auto *field = panel->findChild<QLineEdit *>();
        QVERIFY(field->isVisible());
        field->setText("brief");
        QTest::keyClick(field, Qt::Key_Return);
        QVERIFY(QFile::exists(app.file("brief.wav")));
        QCOMPARE(panel->shown().title, QStringLiteral("brief"));

        auto *category = panel->findChild<Choice *>();
        category->setCurrentIndex(category->findText("Memes"));
        Q_EMIT category->activated(category->currentIndex());
        QVERIFY(QFile::exists(app.file("Memes/brief.wav")));
        QCOMPARE(panel->shown().category, QStringLiteral("Memes"));

        // On another page there is no panel, and the bar has its slider back.
        app.window->openPlace(Place::Speech);
        QVERIFY(!panel->isVisible());
        QVERIFY(bar->showsVolume());
        app.window->openPlace(Place::Sounds);
        QVERIFY(!bar->showsVolume());
        app.library.moveToTrash(app.library.indexOfPath(app.file("Memes/brief.wav")));
        QVERIFY(panel->shown().path.isEmpty());
        app.window->resize(880, 700);
        QTest::qWait(30);
        QVERIFY(!panel->isVisible());
    }

    // --- the overdrive -----------------------------------------------------

    /// Nobody must be left wondering whether it is on.
    void overdriveTakesTheWholeWindow()
    {
        App app;
        const auto restore = qScopeGuard(&plainLook);
        auto *tape = app.find<HazardTape>();
        const QString theme = Theme::currentId();
        const QColor ground = Theme::now().ground;
        QVERIFY(!tape->isVisible());
        QAbstractButton *six = button(app.find<PlayerBar>(), "Everything six times louder");
        QVERIFY(six && six->isVisible());
        six->click();
        QVERIFY(app.player()->boost());
        QVERIFY(Theme::nuclear() && Theme::now().ground != ground);
        QVERIFY(tape->isVisible());
        QCOMPARE(Theme::currentId(), theme); // the chosen one is not forgotten
        const QColor sign = mark().pixelColor(32, 4);
        QVERIFY(sign.red() > 200 && sign.green() > 180 && sign.blue() < 80);
        // The edges burn while it is heard, and go out with it: they used to stay
        // lit for good once the overdrive or the sound had been stopped.
        const auto burning = [&app] {
            const auto all = app.window->centralWidget()->findChildren<QWidget *>(Qt::FindDirectChildrenOnly);
            return std::any_of(all.begin(), all.end(), [](QWidget *w) { return dynamic_cast<Glow *>(w) && w->isVisible(); });
        };
        QVERIFY(!burning());
        app.player()->play(app.file("long.wav"));
        QTRY_VERIFY(burning());
        app.player()->setPaused(app.file("long.wav"), true);
        QVERIFY(!burning());
        app.player()->stopAll();
        app.player()->play(app.file("long.wav"));
        QTRY_VERIFY(burning());
        // It is for the programs on the air as well, and there it has to be told:
        // one's own headphones do not get any louder.
        QVERIFY(app.find<BroadcastRouter>()->boost());
        app.window->openPlace(Place::Air);
        const auto told = [&app] {
            for (QLabel *label : app.find<AirPage>()->findChildren<QLabel *>()) {
                if (label->text().startsWith(QStringLiteral("×6 is on"))) {
                    return true;
                }
            }
            return false;
        };
        QVERIFY(told());
        // From any page and in any window there is a way out of it.
        app.window->resize(430, 620);
        app.window->openPlace(Place::Speech);
        QTest::qWait(30);
        QAbstractButton *off = tape->findChild<QAbstractButton *>();
        QVERIFY(off->isVisible());
        App::press(off, off->rect().center());
        QVERIFY(!app.player()->boost());
        QTRY_VERIFY(!Theme::nuclear() && !tape->isVisible());
        QVERIFY(!six->isChecked());
        QVERIFY(!app.find<BroadcastRouter>()->boost() && !told());
        QVERIFY(!burning());
        QCOMPARE(Theme::now().ground, ground);
        QTRY_VERIFY(app.window->centralWidget()->findChildren<QWidget *>(Qt::FindDirectChildrenOnly).size() < 10);
    }

    // --- the first steps ---------------------------------------------------

    /// A button of any kind that says so.
    static QAbstractButton *pressable(QWidget *in, const QString &text)
    {
        for (QAbstractButton *b : in->findChildren<QAbstractButton *>()) {
            if (b->text() == text && b->isVisible()) {
                return b;
            }
        }
        return nullptr;
    }
    static bool says(QWidget *in, const QString &text)
    {
        const QList<QLabel *> all = in->findChildren<QLabel *>();
        return std::any_of(all.begin(), all.end(), [&](QLabel *l) { return l->isVisible() && l->text() == text; });
    }
    /// Sounds are there, and the program is seen for the first time.
    static void newcomer(App &a)
    {
        writeWav(a.file("long.wav"), 3000);
        writeWav(a.file("short.wav"), 300);
        a.settings.setWelcomed(false);
    }
    /// As it comes from the desktop: to whatever has the keyboard.
    static void type(const App &app, Qt::Key key)
    {
        QWidget *to = app.window->focusWidget();
        QTest::keyClick(to ? to : app.window.get(), key);
    }

    /// Whoever sees the program for the first time is shown round, and nobody else.
    void newcomerIsShownRound()
    {
        {
            App app;
            QVERIFY(!app.find<Welcome>());
        }
        App app(false, &Window::newcomer);
        auto *page = app.find<Welcome>();
        QVERIFY(page && page->isVisible());
        QCOMPARE(page->size(), app.window->centralWidget()->size());
        QCOMPARE(app.window->focusWidget(), page);
        QCOMPARE(page->step(), Welcome::Appearance);
        app.window->resize(1300, 800);
        QCoreApplication::processEvents();
        QCOMPARE(page->size(), app.window->centralWidget()->size());
        QVERIFY(!app.settings.isWelcomed()); // it is not over yet

        // Put aside, they can be found again, and that is said once.
        type(app, Qt::Key_Escape);
        QVERIFY(app.settings.isWelcomed());
        QVERIFY(app.find<Toast>()->message().startsWith(QStringLiteral("The first steps can be found")));
        QTRY_VERIFY(!app.find<Welcome>());
        QVERIFY(app.window->isVisible()); // and Esc has done nothing else
        app.find<Toast>()->dismiss();

        app.window->openPlace(Place::Settings);
        app.find<SettingsPage>()->openSection(SettingsPage::Program);
        QCoreApplication::processEvents();
        QAbstractButton *show = pressable(app.find<SettingsPage>(), QStringLiteral("Show"));
        QVERIFY(show);
        show->click();
        QVERIFY(app.find<Welcome>() && app.find<Welcome>()->isVisible());
        type(app, Qt::Key_Escape);
        QTRY_VERIFY(!app.find<Welcome>());
        QVERIFY(app.find<SettingsPage>()->isVisible()); // back where one was
        QTRY_VERIFY(app.find<Toast>()->message().isEmpty());
    }

    void firstStepsAreGoneThrough()
    {
        App app(false, &Window::newcomer);
        auto *page = app.find<Welcome>();
        // The key service is not there, nor is any sound in this test: there is
        // nothing to be done but to go on, and Enter does.
        for (const auto step : {Welcome::Microphone, Welcome::Keys, Welcome::Sounds}) {
            type(app, Qt::Key_Return);
            QCOMPARE(page->step(), step);
        }
        QVERIFY(!pressable(page, QStringLiteral("Skip"))); // nothing is left to be skipped
        type(app, Qt::Key_Left);
        QCOMPARE(page->step(), Welcome::Keys);
        QVERIFY(says(page, QStringLiteral("The keys need a small service. It is switched on from a terminal")));
        QVERIFY(says(page, HotkeyClient::installCommand()));
        App::press(named(page, "Look"), {15, 15});
        QCOMPARE(page->step(), Welcome::Appearance);
        type(app, Qt::Key_Left); // there is nothing before the first
        QCOMPARE(page->step(), Welcome::Appearance);
        // The title stays in its place, whatever comes under it.
        QSet<int> heights;
        for (int step = 0; step < 4; ++step) {
            page->go(step);
            QTest::qWait(20);
            for (QLabel *label : page->findChildren<QLabel *>()) {
                if (label->isVisible() && label->font().pixelSize() > 25) {
                    heights.insert(label->mapTo(page, QPoint(0, 0)).y());
                }
            }
        }
        QCOMPARE(heights.size(), 1);
        type(app, Qt::Key_Return);
        QVERIFY(app.settings.isWelcomed());
        QTRY_VERIFY(!app.find<Welcome>());
        QVERIFY(app.find<Toast>()->message().isEmpty()); // one has seen it all
        QTest::keyClick(app.window.get(), Qt::Key_L); // and the window hears again
        QCOMPARE(app.find<SearchField>()->text(), QStringLiteral("l"));
    }

    /// The program lies underneath, and none of it is to be seen: nor is it to be
    /// touched. Delete would have thrown away a sound.
    void firstStepsKeepTheKeyboard()
    {
        App app;
        App::press(app.tile(app.file("short.wav")), {40, 40});
        Q_EMIT app.find<SettingsPage>()->welcomeRequested();
        auto *page = app.find<Welcome>();
        QVERIFY(page);
        for (const Qt::Key key : {Qt::Key_Delete, Qt::Key_A, Qt::Key_Space, Qt::Key_F2, Qt::Key_Down}) {
            type(app, key);
            app.window->setFocus(); // where it goes from a menu or a dialog
            QTest::keyClick(app.window.get(), key);
        }
        QVERIFY(QFile::exists(app.file("short.wav")));
        QVERIFY(app.find<SearchField>()->text().isEmpty());
        QVERIFY(!app.player()->isPlaying());
        QCOMPARE(app.grid()->selectedPath(), app.file("short.wav"));
        QCOMPARE(app.window->focusWidget(), page);
        // Tab goes round in it, either way.
        for (const Qt::Key key : {Qt::Key_Tab, Qt::Key_Backtab}) {
            QSet<QWidget *> stops;
            for (int i = 0; i < 40; ++i) {
                type(app, key);
                QWidget *at = app.window->focusWidget();
                QVERIFY2(page->isAncestorOf(at), qPrintable(at->metaObject()->className() + at->accessibleName()));
                QVERIFY(at->isVisible());
                stops.insert(at);
            }
            // The theme that is chosen, the arrows lead on from there; four dots,
            // and two buttons.
            QCOMPARE(stops.size(), 1 + 4 + 2);
        }
    }

    /// Each of the three ways leads out into the program, and what has been chosen
    /// there is to be seen. Nothing chosen after all, and one is still here.
    void firstStepsLeadToTheSounds()
    {
        App app(false, &Window::newcomer);
        const auto page = [&app] { return app.find<Welcome>(); };
        const auto gone = [&page] { return !page() || !page()->isVisible(); };
        page()->go(Welcome::Sounds);
        QCoreApplication::processEvents();
        const auto answer = [](const std::function<void(QFileDialog *)> &how) {
            QTimer::singleShot(150, qApp, [how] {
                auto *dialog = qobject_cast<QFileDialog *>(QApplication::activeModalWidget());
                QVERIFY(dialog);
                how(dialog);
                if (dialog->isVisible()) {
                    dialog->reject(); // whatever comes, the test goes on
                }
            });
        };
        const auto take = [](QFileDialog *dialog, const QString &path) {
            dialog->findChild<QLineEdit *>()->setText(path);
            QMetaObject::invokeMethod(dialog, "accept");
        };
        for (const char *way : {"From the computer", "A whole folder"}) {
            answer([](QFileDialog *dialog) { dialog->reject(); });
            pressable(page(), QLatin1String(way))->click();
            QVERIFY(!gone());
        }

        QTemporaryDir other;
        writeWav(other.filePath(QStringLiteral("fresh.wav")), 300);
        answer([&](QFileDialog *dialog) { take(dialog, other.filePath(QStringLiteral("fresh.wav"))); });
        pressable(page(), QStringLiteral("From the computer"))->click();
        QVERIFY(gone());
        QVERIFY(app.grid()->isVisible());
        QTRY_VERIFY(app.tile(app.file("fresh.wav")));

        QTRY_VERIFY(!page());
        Q_EMIT app.find<SettingsPage>()->welcomeRequested();
        page()->go(Welcome::Sounds);
        QCoreApplication::processEvents();
        answer([&](QFileDialog *dialog) { take(dialog, other.path()); });
        pressable(page(), QStringLiteral("A whole folder"))->click();
        QVERIFY(gone());
        QCOMPARE(app.settings.soundFolder(), other.path());
        QCOMPARE(app.library.rootPath(), other.path());

        QTRY_VERIFY(!page());
        Q_EMIT app.find<SettingsPage>()->welcomeRequested();
        page()->go(Welcome::Sounds);
        QCoreApplication::processEvents();
        pressable(page(), QStringLiteral("From the catalog"))->click();
        QVERIFY(gone());
        QVERIFY(app.find<CatalogPage>()->isVisible());

        // From the tray as well one gets to see what one has asked for.
        QTRY_VERIFY(!page());
        Q_EMIT app.find<SettingsPage>()->welcomeRequested();
        app.window->openPlace(Place::Settings);
        QVERIFY(gone());
        QVERIFY(app.find<SettingsPage>()->isVisible());
    }

    /// A sound dropped on the window is added from here as from anywhere. Until
    /// there is one, none of the buttons says that this is the end.
    void filesAreDroppedOnTheFirstSteps()
    {
        App app(false, [](App &a) { a.settings.setWelcomed(false); });
        auto *page = app.find<Welcome>();
        page->go(Welcome::Sounds);
        QTest::qWait(250);
        const auto calls = [page] {
            QAbstractButton *done = pressable(page, QStringLiteral("Done"));
            const QImage picture = done->grab().toImage();
            return picture.pixelColor(QPoint(6, done->height() / 2) * picture.devicePixelRatio()) == Theme::now().accent;
        };
        QVERIFY(!calls());
        QTemporaryDir other;
        writeWav(other.filePath(QStringLiteral("fresh.wav")), 300);
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(other.filePath(QStringLiteral("fresh.wav")))});
        QDragEnterEvent enter(QPointF(300, 300), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(app.window.get(), &enter);
        QDropEvent drop(QPointF(300, 300), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(app.window.get(), &drop);
        QTRY_COMPARE(app.library.sounds().size(), 1);
        QVERIFY(calls());
        QVERIFY(page->isVisible());
        // What is said about it stands clear of the row at the foot.
        auto *toast = app.find<Toast>();
        QVERIFY(toast->message().contains(QStringLiteral("fresh")));
        QVERIFY(toast->geometry().bottom() <= page->height() - Welcome::kFoot);
        QVERIFY(toast->isVisible() && !toast->visibleRegion().isEmpty());
    }

    void lookIsChosenInTheFirstSteps()
    {
        App app(false, &Window::newcomer);
        const auto restore = qScopeGuard(&plainLook);
        auto *page = app.find<Welcome>();
        const auto swatches = [&app] {
            QList<QAbstractButton *> all;
            for (QAbstractButton *b : app.window->findChildren<QAbstractButton *>()) {
                if (b->accessibleName() == QStringLiteral("Mint") && b->width() == 64) {
                    all << b;
                }
            }
            return all;
        };
        QCOMPARE(swatches().size(), 2); // here and in the settings
        // Something in the timeline, to be known by if it comes out.
        app.grid()->setSelectedPath(app.file("long.wav"));
        Q_EMIT app.grid()->selectionChanged(app.file("long.wav"));
        QTRY_COMPARE(app.timeline()->durationMs(), 3000);
        QTest::qWait(1300); // past the light that runs through the lamps
        const QImage before = app.window->grab().toImage();
        for (QAbstractButton *b : swatches()) {
            if (page->isAncestorOf(b)) {
                App::press(b, {32, 32});
            }
        }
        QCOMPARE(Theme::currentId(), QStringLiteral("mint"));
        QCOMPARE(app.settings.theme(), QStringLiteral("mint"));
        QCOMPARE(app.find<SearchField>()->text(), QString());
        // The new look comes in a wave. What moves is drawn over it, and the
        // timeline underneath all of this used to come out on top. The wave is led
        // through its way by hand: how fast this machine is has nothing to do with it.
        QVariantAnimation *way = nullptr;
        for (QWidget *w : app.window->centralWidget()->findChildren<QWidget *>(Qt::FindDirectChildrenOnly)) {
            way = dynamic_cast<Blast *>(w) ? w->findChild<QVariantAnimation *>() : way;
        }
        QVERIFY(way);
        way->start(); // it would by itself, with the first frame
        way->pause();
        std::vector<QImage> during;
        const int length = way->duration();
        for (int step = 0; step < 40; ++step) {
            way->setCurrentTime(length * step / 40);
            during.push_back(app.window->grab().toImage());
        }
        way->setCurrentTime(length);
        QTest::qWait(100);
        const QImage after = app.window->grab().toImage();
        QVERIFY(before != after);
        const QRect line(app.timeline()->mapTo(app.window.get(), QPoint(0, 0)), app.timeline()->size());
        // Once the edge of the wave is past the place, it looks as it will at the end,
        // though the wave is still on its way elsewhere.
        QVERIFY(std::any_of(during.begin(), during.end(), [&](const QImage &moment) {
            return moment != after && moment.copy(line) == after.copy(line);
        }));
        for (QAbstractButton *b : swatches()) {
            QVERIFY(b->isChecked()); // both know of it
        }
    }

    /// The first key is given and tried without leaving the place.
    void firstKeyIsTriedOnTheSpot()
    {
        if (!qEnvironmentVariableIsSet("PIPECAST_HOTKEYD_SOCKET")) {
            QSKIP("needs tests/with-private-pipewire.sh");
        }
        FakeKeyService keys;
        App app(false, &Window::newcomer);
        auto *page = app.find<Welcome>();
        page->go(Welcome::Keys);
        QTRY_VERIFY(pressable(page, QStringLiteral("Choose a key")));
        type(app, Qt::Key_Return); // it is what says "press me"
        auto *prompt = app.find<KeyPrompt>();
        QVERIFY(prompt->isAsking());
        QWidget *top = app.window->childAt(app.window->rect().center());
        QVERIFY(top == prompt || prompt->isAncestorOf(top)); // above the page, not under it
        QTRY_VERIFY(keys.heard.contains(QStringLiteral("LEARN")));
        keys.say("LEARNED 82 0");
        QTRY_COMPARE(app.settings.hotkeyBindings().value(QStringLiteral("stop-all")), QStringLiteral("82"));
        QVERIFY(says(page, QStringLiteral("Press Num 0, in any window")));
        QVERIFY(!says(page, QStringLiteral("It works")));
        QTRY_VERIFY(prompt->isOver() && !prompt->isVisible());

        app.player()->play(app.file("long.wav"));
        QVERIFY(app.player()->isPlaying());
        keys.say("DOWN 82 0 1");
        QTRY_VERIFY(says(page, QStringLiteral("It works")));
        QVERIFY(!app.player()->isPlaying()); // and it really does
        type(app, Qt::Key_Return);
        QCOMPARE(page->step(), Welcome::Sounds); // nothing more to be done there

        // Another key has not been tried yet.
        page->go(Welcome::Keys);
        app.settings.bindKey(QStringLiteral("stop-all"), QStringLiteral("79"));
        QVERIFY(says(page, QStringLiteral("Press Num 1, in any window")));
    }

    /// The service that reads the keyboard is switched on by a button; it used to
    /// take a terminal and the folder the program had been built in.
    void keyServiceIsSwitchedOnByAButton()
    {
        if (!qEnvironmentVariableIsSet("PIPECAST_HOTKEYD_SOCKET")) {
            QSKIP("needs tests/with-private-pipewire.sh");
        }
        QLocalServer::removeServer(qEnvironmentVariable("PIPECAST_HOTKEYD_SOCKET"));
        QTemporaryDir dir;
        const QByteArray at = dir.path().toUtf8();
        const QString script = dir.filePath(QStringLiteral("share/scripts/install-hotkeyd.sh"));
        FakeRelease::put(script, "#!/bin/bash\necho x >> " + at + "/ran\n"
                                 "[ $(wc -l < " + at + "/ran) = 1 ] && { printf '\\033[1;31m==>\\033[0m Root is needed\\n' >&2; exit 1; }\n"
                                 "echo done\n");
        FakeRelease::put(dir.filePath(QStringLiteral("share/bin/pipecast-hotkeyd")), "#!/bin/sh\n");
        // The first time the window with the password is closed.
        FakeRelease::put(dir.filePath(QStringLiteral("tools/pkexec")),
                         "#!/bin/bash\necho \"$*\" >> " + at + "/asked\n[ $(wc -l < " + at + "/asked) = 1 ] && exit 126\nexec \"$@\"\n");
        const QByteArray path = qgetenv("PATH");
        const QByteArray installer = qgetenv("PIPECAST_HOTKEYD_INSTALLER");
        const auto restore = qScopeGuard([&] {
            qputenv("PATH", path);
            qputenv("PIPECAST_HOTKEYD_INSTALLER", installer);
        });
        qputenv("PATH", at + "/tools:" + path);
        qputenv("PIPECAST_HOTKEYD_INSTALLER", script.toUtf8());

        App app(false, &Window::newcomer);
        auto *page = app.find<Welcome>();
        page->go(Welcome::Keys);
        QCoreApplication::processEvents();
        QVERIFY(says(page, QStringLiteral("The keys need a small service")));
        QAbstractButton *button = pressable(page, QStringLiteral("Switch on"));
        QVERIFY(button);
        button->click();
        QVERIFY(says(page, QStringLiteral("Waiting for the password")));
        QVERIFY(!button->isEnabled());
        QTRY_VERIFY(says(page, QStringLiteral("Without the password nothing has been changed")));
        QTRY_VERIFY(button->isEnabled());
        QCOMPARE(button->text(), QStringLiteral("Once more"));
        type(app, Qt::Key_Return);
        QTRY_VERIFY(says(page, QStringLiteral("It did not work: Root is needed"))); // without the colours of a terminal
        button->click();
        QTRY_VERIFY(says(page, QStringLiteral("Starting the key service")));
        FakeKeyService keys;
        QTRY_VERIFY_WITH_TIMEOUT(pressable(page, QStringLiteral("Choose a key")), 6000);
        QFile asked(dir.filePath(QStringLiteral("asked")));
        QVERIFY(asked.open(QIODevice::ReadOnly));
        const QByteArray line = "bash " + script.toUtf8() + '\n';
        QCOMPARE(asked.readAll(), line + line + line);

        // The settings have the same button, and in a window of its own.
        keys.server.close();
        keys.client->disconnectFromServer();
        QLocalServer::removeServer(qEnvironmentVariable("PIPECAST_HOTKEYD_SOCKET"));
        auto *settings = app.find<SettingsPage>();
        app.window->openPlace(Place::Settings);
        settings->openSection(SettingsPage::Keys);
        QTRY_VERIFY(pressable(settings, QStringLiteral("Switch on")));
        QVERIFY(says(settings, QStringLiteral("The keys need a small service")));
        // Where there is nothing to install it with, there is no button.
        qputenv("PIPECAST_HOTKEYD_INSTALLER", at + "/nowhere");
        settings->refresh();
        QVERIFY(!pressable(settings, QStringLiteral("Switch on")));
        QVERIFY(says(settings, HotkeyClient::installCommand()));
    }

    /// Nothing about it while there is nowhere to go; one press if there is one
    /// place, and a choice if there are more.
    void thanksGoWhereTheyAreTold()
    {
        const auto restore = qScopeGuard([usual = Support::places()] { Support::places() = usual; });
        Support::places().clear();
        const auto button = [](App &app) {
            app.window->openPlace(Place::Settings);
            app.find<SettingsPage>()->openSection(SettingsPage::Program);
            QCoreApplication::processEvents();
            return pressable(app.find<SettingsPage>(), QStringLiteral("Support"));
        };
        {
            App app;
            QVERIFY(!button(app));
        }
        Opened opened;
        QDesktopServices::setUrlHandler(QStringLiteral("https"), &opened, "open");
        const auto handler = qScopeGuard([] { QDesktopServices::unsetUrlHandler(QStringLiteral("https")); });
        Support::places() = {{QStringLiteral("One"), QUrl(QStringLiteral("https://example.org/one"))}};
        {
            App app;
            QVERIFY(button(app));
            button(app)->click();
            QCOMPARE(opened.urls, QList<QUrl>({QUrl(QStringLiteral("https://example.org/one"))}));
        }
        Support::places().append({QStringLiteral("Two"), QUrl(QStringLiteral("https://example.org/two"))});
        App app;
        QAbstractButton *support = button(app);
        App::chooseFromMenu(QStringLiteral("Two"));
        support->click();
        QCOMPARE(opened.urls.last(), QUrl(QStringLiteral("https://example.org/two")));
        QCOMPARE(opened.urls.size(), 2);
    }
};

QTEST_MAIN(Window)
#include "window.moc"
