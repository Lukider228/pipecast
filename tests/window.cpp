// What one does to the window and what comes of it. No sound needed: a sound
// counts as started once the player has it.

#include "support.h"

#include "audio/WaveCache.h"
#include "input/KeyNames.h"
#include "ui/AirPage.h"
#include "ui/CatalogPage.h"
#include "ui/ColourPicker.h"
#include "ui/MasterVolume.h"
#include "ui/Overdrive.h"
#include "ui/PlayerBar.h"
#include "ui/SearchField.h"
#include "ui/SettingsPage.h"
#include "ui/SoundPanel.h"
#include "ui/SpeechPage.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QAbstractItemView>
#include <QElapsedTimer>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QScopeGuard>
#include <QScrollArea>
#include <QSignalSpy>
#include <QSpinBox>
#include <QWheelEvent>

using namespace sp;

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

    /// With several sounds at once one sees which they are, and stops one.
    void oneOfManyCanBeStopped()
    {
        App app;
        app.window->resize(1500, 800);
        QTest::qWait(30);
        app.settings.setSingleSoundMode(false);
        app.player()->play(app.file("long.wav"));
        app.player()->play(app.file("short.wav"));
        app.player()->play(app.file("short.wav"));
        auto *bar = app.find<PlayerBar>();
        QSignalSpy stopped(bar, &PlayerBar::voiceStopRequested);
        QSignalSpy chosen(bar, &PlayerBar::voiceChosen);
        // Pressed all along the line where the chips stand: the first cross is
        // that of the sound that was started first.
        QWidget *chips = nullptr;
        for (QWidget *w : bar->findChildren<QWidget *>(Qt::FindDirectChildrenOnly)) {
            if (w->isVisible() && !qobject_cast<QAbstractButton *>(w) && !qobject_cast<Slider *>(w)
                && !qobject_cast<QLineEdit *>(w)) {
                chips = w;
            }
        }
        QVERIFY(chips);
        App::press(chips, {8, chips->height() / 2});
        QCOMPARE(chosen.size(), 1);
        QCOMPARE(app.grid()->selectedPath(), app.file("long.wav"));
        for (int x = 0; x < chips->width() && stopped.isEmpty(); x += 6) {
            App::press(chips, {x, chips->height() / 2});
        }
        QCOMPARE(stopped.size(), 1);
        QCOMPARE(app.player()->voices().size(), 2);
        QVERIFY(!app.player()->find(app.file("long.wav")));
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
        QVERIFY(button(bar, "Create a category"));
        button(bar, "Create a category")->click();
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
            QVERIFY(app.find<Toast>()->isVisible());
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
        QTRY_VERIFY(!app.find<Toast>()->isVisible());
        QCOMPARE(app.settings.hotkeyBindings().value(action), QStringLiteral("77"));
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
        QVERIFY(app.tile(path)->hasImage());
        const QImage shown = app.tile(path)->grab().toImage();
        QVERIFY(shown.pixelColor(shown.width() - 12, shown.height() / 2).red() > 150);
        // Moved away or deleted: the tile is an ordinary one again.
        app.grid()->updateImage(path, app.file("no such picture.png"));
        QVERIFY(app.tile(path)->grab().toImage().pixelColor(shown.width() - 12, shown.height() / 2).red() < 100);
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
        QVERIFY(!VirtualMic::restartBridge(&error));
        QVERIFY(!error.isEmpty());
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

        // Set apart, and together again.
        button(volume, "Set it apart")->click();
        QVERIFY(mine->isVisible());
        mine->setValue(90);
        QCOMPARE(theirs->value(), 40);
        QVERIFY(std::abs(app.settings.micVolume() - 0.4f) < 0.001f);
        QVERIFY(std::abs(app.settings.monitorVolume() - 0.9f) < 0.001f);
        button(volume, "One volume")->click();
        QCOMPARE(mine->value(), 40); // yours follows theirs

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
        const QImage before = tile->grab().toImage();
        QWidget *row = categoryRow(app, SoundLibrary::rootCategoryLabel());
        QTimer::singleShot(80, qApp, [] {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            QVERIFY(menu);
            QWidget *hues = named(menu, "Colour");
            QVERIFY(hues);
            App::press(hues, {8 + 33 * 3 + 16, 21}); // the fourth of them
        });
        App::press(row, {18, 17}); // the colour itself opens it
        QCOMPARE(app.settings.categoryHues().value(SoundLibrary::rootToken()), 3);
        QVERIFY(tile->grab().toImage() != before);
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
            QCOMPARE(mark().pixelColor(32, 4).rgb(), look.accent.rgb());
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
        Icons::publish();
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
        QCOMPARE(QImage(root + "48x48/apps/pipecast.png").pixelColor(24, 6).rgb(), Theme::usualAccent().rgb());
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
            for (const QColor &hue : l.hues) {
                QVERIFY2(Theme::contrast(hue, l.tile) >= 3 && Theme::contrast(hue, l.well) >= 3,
                         qPrintable(QStringLiteral("%1: wave %2").arg(name, hue.name())));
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
        QCOMPARE(Theme::now().accent, Theme::themeAccent());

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
        // From any page and in any window there is a way out of it.
        app.window->resize(430, 620);
        app.window->openPlace(Place::Speech);
        QTest::qWait(30);
        QAbstractButton *off = tape->findChild<QAbstractButton *>();
        QVERIFY(off->isVisible());
        App::press(off, off->rect().center());
        QVERIFY(!app.player()->boost() && !Theme::nuclear() && !tape->isVisible());
        QVERIFY(!six->isChecked());
        QVERIFY(!burning());
        QCOMPARE(Theme::now().ground, ground);
        QTRY_VERIFY(app.window->centralWidget()->findChildren<QWidget *>(Qt::FindDirectChildrenOnly).size() < 9);
    }
};

QTEST_MAIN(Window)
#include "window.moc"
