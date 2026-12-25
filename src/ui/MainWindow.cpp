#include "ui/MainWindow.h"

#include "audio/AudioEngine.h"
#include "audio/BroadcastRouter.h"
#include "audio/DecodeManager.h"
#include "audio/Speech.h"
#include "audio/VirtualMic.h"
#include "audio/WaveCache.h"
#include "core/Search.h"
#include "core/Settings.h"
#include "core/SoundLibrary.h"
#include "input/HotkeyClient.h"
#include "input/KeyNames.h"
#include "net/UpdateChecker.h"
#include "ui/AirPage.h"
#include "ui/CatalogPage.h"
#include "ui/MasterVolume.h"
#include "ui/Overdrive.h"
#include "ui/PageStack.h"
#include "ui/SearchField.h"
#include "ui/SettingsPage.h"
#include "ui/SoundGrid.h"
#include "ui/SoundPanel.h"
#include "ui/SpeechPage.h"
#include "ui/Theme.h"
#include "ui/Timeline.h"
#include "ui/TimeFormat.h"
#include "ui/TrayIcon.h"

#include <QApplication>
#include <QCloseEvent>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QSignalBlocker>
#include <QToolTip>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidgetAction>

#include <algorithm>
#include <cmath>

namespace sp {
namespace {

constexpr const char *kStopAll = "stop-all";
constexpr const char *kPause   = "pause-resume";

constexpr int kMinGainPercent = 2;
constexpr int kMaxGainPercent = 200;

/// Below this width the sidebar would leave no room for the sounds.
constexpr int kNarrow = 640;

/// From this width on there is room for everything about the selected sound
/// beside the sounds, and they still stand three in a row.
constexpr int kRoomy = 1180;

/// What new sounds are levelled to while there is nothing to go by: the level
/// broadcasters agreed on.
constexpr double kUsualLufs = -23.0;

/// The red strip across the top. Only ever seen when something is wrong.
class Banner : public QWidget {
public:
    using QWidget::QWidget;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter(this).fillRect(rect(), Theme::danger());
    }
};

} // namespace

MainWindow::MainWindow(Settings *settings, SoundLibrary *library, AudioEngine *engine,
                       DecodeManager *decoder, VirtualMic *virtualMic, PipeWireGraph *graph,
                       QWidget *parent)
    : QMainWindow(parent)
    , m_settings(settings)
    , m_library(library)
    , m_engine(engine)
    , m_decoder(decoder)
    , m_virtualMic(virtualMic)
    , m_graph(graph)
{
    setWindowTitle(QStringLiteral("Pipecast"));
    setAcceptDrops(true);
    // The window itself takes the keyboard whenever no field has it: letters
    // go into the search, the arrows walk over the sounds.
    setFocusPolicy(Qt::StrongFocus);
    setMinimumSize(430, 460);
    resize(880, 700);

    m_waves = new WaveCache(this);
    m_player = new Player(m_settings, m_library, m_engine, m_decoder, this);
    m_speech = new Speech(this);
    m_router = new BroadcastRouter(m_settings, m_graph, this);
    m_hotkeys = new HotkeyClient(this);

    buildUi();
    connectParts();
    connectPanel();
    connectTimeline();
    connectCatalog();
    restoreState();
    registerShortcuts();
    buildTray();
    setFocus();
}

MainWindow::~MainWindow() = default;

// ---------------------------------------------------------------------------
// Putting it together
// ---------------------------------------------------------------------------

void MainWindow::buildUi()
{
    auto *central = new QWidget(this);
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // --- when something is wrong -------------------------------------------
    //
    // While the microphone works there is nothing to say about it. When it
    // does not, nothing else matters: the others hear nothing, and one finds
    // out from them, if at all.
    m_trouble = new Banner(central);
    m_trouble->setObjectName(QStringLiteral("trouble"));
    auto *trouble = new QHBoxLayout(m_trouble);
    trouble->setContentsMargins(18, 7, 10, 7);
    trouble->setSpacing(14);
    m_troubleText = new QLabel(m_trouble);
    m_troubleText->setFont(Theme::text(16));
    m_troubleText->setWordWrap(true);
    m_troubleText->setStyleSheet(QStringLiteral("color: white;"));
    trouble->addWidget(m_troubleText, 1);
    auto *fix = new Button(tr("Put it right"), m_trouble, Button::Kind::Danger);
    fix->setHeight(36);
    connect(fix, &QAbstractButton::clicked, this, [this] {
        openPlace(Place::Settings);
        m_settingsPage->showMicrophone();
    });
    trouble->addWidget(fix);
    m_trouble->hide();
    root->addWidget(m_trouble);

    m_tape = new HazardTape(central);
    root->addWidget(m_tape);

    // Two screens: the program and its settings, which cover all of it but the
    // bar with the sound.
    m_screens = new PageStack(central);
    root->addWidget(m_screens, 1);
    m_main = new QWidget;
    auto *whole = new QVBoxLayout(m_main);
    whole->setContentsMargins(0, 0, 0, 0);
    whole->setSpacing(0);
    m_screens->addPage(m_main);

    auto *middle = new QHBoxLayout;
    middle->setContentsMargins(0, 0, 0, 0);
    middle->setSpacing(0);
    m_sidebar = new Sidebar(m_main);
    m_volume = new MasterVolume(m_settings, m_sidebar);
    m_sidebar->setFoot(m_volume);
    middle->addWidget(m_sidebar);
    auto *right = new QVBoxLayout;
    right->setContentsMargins(0, 0, 0, 0);
    right->setSpacing(0);
    // In a widget of its own, hidden together with it: a row that is left in
    // the layout with nothing in it but margins limits the whole column to
    // the width of those margins.
    m_placesRow = new QWidget(m_main);
    m_placesLayout = new QVBoxLayout(m_placesRow);
    m_placesLayout->setContentsMargins(16, 12, 16, 0);
    m_places = new Choice(tr("Where to go"), m_placesRow);
    m_placesLayout->addWidget(m_places);
    m_placesRow->hide();
    right->addWidget(m_placesRow);
    m_pages = new PageStack(m_main);
    right->addWidget(m_pages, 1);
    middle->addLayout(right, 1);
    whole->addLayout(middle, 1);

    // --- the sounds --------------------------------------------------------
    m_soundsPage = new QWidget;
    auto *beside = new QHBoxLayout(m_soundsPage);
    beside->setContentsMargins(0, 0, 0, 0);
    beside->setSpacing(0);
    auto *sounds = new QVBoxLayout;
    beside->addLayout(sounds, 1);
    m_panel = new SoundPanel(m_soundsPage);
    m_panel->hide();
    beside->addWidget(m_panel);
    sounds->setContentsMargins(0, 14, 0, 0);
    sounds->setSpacing(10);
    auto *top = new QHBoxLayout;
    top->setContentsMargins(16, 0, 16, 0);
    top->setSpacing(10);
    m_search = new SearchField(tr("Find a sound"), m_soundsPage);
    top->addWidget(m_search, 1);
    m_add = new Button(tr("Add"), m_soundsPage);
    m_add->setIcon(Icon::Plus);
    m_add->setToolTip(tr("Add files from the disk. They can also be dropped on the window"));
    top->addWidget(m_add);
    sounds->addLayout(top);
    m_grid = new SoundGrid(m_waves, m_soundsPage);
    sounds->addWidget(m_grid, 1);
    m_pages->addPage(m_soundsPage);

    m_catalog = new CatalogPage(m_settings);
    m_pages->addPage(m_catalog);
    m_speechPage = new SpeechPage(m_speech, m_settings);
    m_pages->addPage(m_speechPage);
    m_airPage = new AirPage(m_router);
    m_pages->addPage(m_airPage);
    m_settingsPage = new SettingsPage(m_settings, m_virtualMic, m_hotkeys);
    m_settingsPage->soundName = [this](const QString &path) {
        const Sound *sound = m_library->find(path);
        return sound ? sound->title() : QString();
    };
    m_screens->addPage(m_settingsPage);

    m_timeline = new Timeline(m_main);
    whole->addWidget(m_timeline);
    m_bar = new PlayerBar(central);
    root->addWidget(m_bar);
    setCentralWidget(central);

    m_glow[0] = new Glow(Glow::Edge::Left, central);
    m_glow[1] = new Glow(Glow::Edge::Right, central);
    m_toast = new Toast(central);
    m_toast->setLift(Timeline::kHeight + m_bar->height() + 10);
}

void MainWindow::connectParts()
{
    // --- where to go -------------------------------------------------------
    connect(m_sidebar, &Sidebar::placeRequested, this, &MainWindow::openPlace);
    connect(m_sidebar, &Sidebar::categoryChanged, this, [this](const QString &category) {
        m_settings->setLastCategory(category);
        {
            const QSignalBlocker blocker(m_search);
            m_search->clear();
        }
        m_sidebar->setSearching(false);
        refreshGrid(true);
        openPlace(Place::Sounds);
    });
    connect(m_places, &QComboBox::activated, this, [this](int index) {
        const QVariant data = m_places->itemData(index);
        if (data.typeId() == QMetaType::Int) {
            openPlace(Place(data.toInt()));
            return;
        }
        const QString category = data.toString();
        m_sidebar->setCurrentCategory(data.isNull() ? QString() : category);
        Q_EMIT m_sidebar->categoryChanged(m_sidebar->currentCategory());
    });

    // --- the categories ----------------------------------------------------
    connect(m_sidebar, &Sidebar::categoryCreated, this, [this](const QString &name) {
        QString error;
        if (!m_library->createCategory(name, &error)) {
            m_toast->say(error);
            return;
        }
        m_sidebar->setCurrentCategory(name);
        Q_EMIT m_sidebar->categoryChanged(name);
    });
    connect(m_sidebar, &Sidebar::categoryRenamed, this, [this](const QString &from, const QString &to) {
        // Asked beforehand: by the time the library has reported the change
        // the old name is gone, and the sidebar has fallen back to the main
        // folder.
        const bool wasOpen = m_sidebar->currentCategory() == from;
        if (m_hues.contains(from)) {
            m_hues.insert(to, m_hues.value(from)); // the colour goes with it
        }
        QString error;
        if (!m_library->renameCategory(from, to, &error)) {
            m_toast->say(error);
            return;
        }
        m_hues.remove(from);
        m_settings->setCategoryHues(m_hues);
        m_settings->setCategoryOrder(m_library->categoryOrder());
        if (wasOpen) {
            m_sidebar->setCurrentCategory(to);
            m_settings->setLastCategory(to);
            refreshGrid();
        }
    });
    connect(m_sidebar, &Sidebar::orderChanged, this, [this](QStringList order) {
        const qsizetype root = order.indexOf(SoundLibrary::rootCategoryLabel());
        if (root >= 0) {
            order[root] = SoundLibrary::rootToken();
        }
        m_library->setCategoryOrder(order);
        m_settings->setCategoryOrder(order);
    });
    connect(m_sidebar, &Sidebar::hueChosen, this, [this](const QString &category, int hue) {
        m_hues.insert(category == SoundLibrary::rootCategoryLabel() ? SoundLibrary::rootToken() : category, hue);
        m_settings->setCategoryHues(m_hues);
        refreshCategories();
        refreshGrid();
        m_inTimeline.clear(); // its wave has that colour too
        refreshShown();
    });
    connect(m_sidebar, &Sidebar::openFolderRequested, this, [this](const QString &category) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(folderOf(category)));
    });
    connect(m_sidebar, &Sidebar::filesDropped, this, &MainWindow::importFiles);

    // --- the sounds --------------------------------------------------------
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString &text) {
        m_stepped = false;
        m_sidebar->setSearching(!text.trimmed().isEmpty());
        refreshGrid();
    });
    connect(m_search, &QLineEdit::returnPressed, this, [this] {
        // The first of what was found, unless the arrows have been used to
        // point at another one.
        const QString path = m_stepped ? m_selected : m_grid->firstPath();
        if (!path.isEmpty() && !m_search->text().trimmed().isEmpty()) {
            m_player->play(path);
        }
    });
    connect(m_add, &QAbstractButton::clicked, this, [this] {
        const QStringList files = QFileDialog::getOpenFileNames(
            this, tr("Choose sounds"), QDir::homePath(),
            tr("Audio (*.mp3 *.wav *.ogg *.opus *.flac *.m4a *.aac *.mp4 *.webm);;All files (*)"));
        importFiles(files, m_sidebar->currentCategory());
    });
    connect(m_grid, &SoundGrid::selectionChanged, this, &MainWindow::select);
    connect(m_grid, &SoundGrid::activated, this, [this](const QString &path) { m_player->play(path); });
    connect(m_grid, &SoundGrid::listenRequested, this, &MainWindow::listenAlone);
    connect(m_grid, &SoundGrid::menuRequested, this,
            [this](const QString &path, const QPoint &where) { openSoundMenu(path, where); });
    connect(m_grid, &SoundGrid::gainStepRequested, this, [this](const QString &path, int step) {
        if (const Sound *sound = m_library->find(path)) {
            // Rounded rather than truncated: 0.95f × 100 is 94.99999, and the
            // step used to be counted from 94 while the screen said 95.
            const int percent = std::clamp(qRound(sound->gain() * 100) + step,
                                           kMinGainPercent, kMaxGainPercent);
            setGain(path, percent);
            QToolTip::showText(QCursor::pos(), tr("%1: %2 %").arg(sound->title(), QString::number(percent)), this);
        }
    });
    connect(m_grid, &SoundGrid::orderChanged, this, [this](const QStringList &paths) {
        const QString category = m_sidebar->currentCategory();
        m_library->reorderCategory(
            category == SoundLibrary::rootCategoryLabel() ? QString() : category, paths);
    });
    connect(m_grid, &SoundGrid::dragMoved, m_sidebar, &Sidebar::highlightDropTarget);
    m_grid->onDroppedOutside = [this](const QString &path, const QPoint &globalPos) {
        const QString target = m_sidebar->highlightDropTarget(globalPos);
        m_sidebar->clearDropTarget();
        return !target.isNull() && moveSoundTo(path, target);
    };
    connect(m_grid, &SoundGrid::footerClicked, this, [this] {
        // What was typed in the wrong layout is searched for in the right one:
        // whichever of the two has found anything here is what was meant.
        const QString typed = m_search->text().trimmed();
        const QString other = inOtherLayout(typed);
        bool meantOther = false;
        for (const Sound &sound : m_library->sounds()) {
            meantOther = meantOther || (!sound.title().contains(typed, Qt::CaseInsensitive)
                                        && sound.title().contains(other, Qt::CaseInsensitive));
        }
        openPlace(Place::Catalog);
        m_catalog->search(meantOther ? other : typed);
    });

    connect(m_library, &SoundLibrary::pathsMoved, this, &MainWindow::onPathsMoved);
    connect(m_library, &SoundLibrary::libraryChanged, this, &MainWindow::onLibraryChanged);
    connect(m_waves, &WaveCache::ready, this, [this](const QString &path) {
        const WaveThumbPtr wave = m_waves->get(path);
        Sound *sound = m_library->find(path);
        if (wave && sound && sound->durationMs() != wave->durationMs) {
            sound->setDurationMs(wave->durationMs);
            m_grid->updateDuration(path, wave->durationMs);
        }
        levelNewcomers();
    });

    // --- playing -----------------------------------------------------------
    connect(m_player, &Player::changed, this, &MainWindow::followPlayer);
    connect(m_player, &Player::moved, this, [this] {
        m_grid->showVoices(m_player->voices());
        refreshBar();
        if (Theme::nuclear() && isVisible()) {
            burn(m_player->levelNow());
        }
    });
    connect(m_player, &Player::failed, this, [this](const QString &message) { m_toast->say(message); });

    // --- speech ------------------------------------------------------------
    connect(m_speechPage, &SpeechPage::saying, this, [this] {
        // One at a time: the last phrase is cut short by the press and not only
        // once the next one has been made.
        if (m_settings->singleSoundMode()) {
            m_player->stop(Player::Kind::Phrase);
        }
    });
    connect(m_speech, &Speech::ready, this, [this](const QString &wav, const QString &phrase) {
        // The voices put out different levels: SAM is nearly 12 dB louder than
        // espeak. Without levelling, a change of voice would be a change of
        // volume at the other end.
        m_player->playPhrase(wav, phrase, m_speech->currentVoiceGain());
    });
    connect(m_speech, &Speech::failed, this, [this](const QString &reason) { m_toast->say(reason); });

    // --- the air, the settings ---------------------------------------------
    connect(m_volume, &MasterVolume::changed, m_player, &Player::applyVolumes);
    connect(m_router, &BroadcastRouter::enabledChanged, m_sidebar, &Sidebar::setOnAir);
    connect(m_router, &BroadcastRouter::failed, this,
            [this](const QString &reason) { m_toast->say(reason); });
    connect(m_settingsPage, &SettingsPage::folderChanged, m_library, &SoundLibrary::setRootPath);
    connect(m_settingsPage, &SettingsPage::openFolderRequested, this, [this] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_library->rootPath()));
    });
    connect(m_settingsPage, &SettingsPage::closeRequested, this, [this] { openPlace(m_cameFrom); });
    connect(m_settingsPage, &SettingsPage::themeChosen, this, [this](const QString &id) {
        changeLook([&] {
            m_settings->setTheme(id);
            Theme::set(id);
        }, true);
    });
    connect(m_settingsPage, &SettingsPage::accentChosen, this, [this](const QColor &colour, bool finished) {
        changeLook([&] {
            Theme::setAccent(colour);
            if (finished) {
                m_settings->setAccent(colour.isValid() ? colour.name() : QString());
            }
        }, finished);
    });
    connect(m_settingsPage, &SettingsPage::iconColourChosen, this, [this](const QColor &colour, bool finished) {
        changeLook([&] {
            Theme::setIconColour(colour);
            if (finished) {
                m_settings->setIconColour(colour.isValid() ? colour.name() : QString());
            }
        }, finished);
    });
    connect(m_settingsPage, &SettingsPage::soundViewChanged, this, [this](const QString &view) {
        m_grid->setStyle(view == QLatin1String("rows") ? SoundGrid::Style::Rows : SoundGrid::Style::Tiles);
    });
    connect(m_settingsPage, &SettingsPage::microphoneChanged, this, [this] { m_virtualMic->check(); });
    connect(m_settingsPage, &SettingsPage::updateCheckRequested, this, &MainWindow::checkForUpdates);
    connect(m_settingsPage, &SettingsPage::message, this, [this](const QString &text) { m_toast->say(text); });
    connect(m_settings, &Settings::hotkeysChanged, this, &MainWindow::applyKeys);
    connect(Theme::notifier(), &Theme::Notifier::changed, this, [this] {
        m_inTimeline.clear(); // the colour of a category is another one now
        refreshShown();
    });
    connect(m_virtualMic, &VirtualMic::statusChanged, this, &MainWindow::onVirtualMicStatusChanged);
}

/// The panel acts on the selected sound: what is shown is what is changed.
void MainWindow::connectPanel()
{
    connect(m_panel, &SoundPanel::gainChanged, this, [this](int percent) { setGain(m_selected, percent); });
    connect(m_panel, &SoundPanel::keyRequested, this, [this] {
        if (m_wantsKey == m_selected) {
            stopAskingForKey(); // a second press takes the question back
        } else {
            askForKey(m_selected);
        }
    });
    connect(m_panel, &SoundPanel::keyCleared, this, [this] {
        stopAskingForKey();
        m_settings->bindKey(QString::fromLatin1(kSoundActionPrefix) + m_selected, {});
    });
    connect(m_panel, &SoundPanel::categoryChosen, this, [this](const QString &category) {
        moveSoundTo(m_selected, category);
        refreshPanel(); // it may have been refused
    });
    connect(m_panel, &SoundPanel::listenRequested, this, [this] { listenAlone(m_selected); });
    connect(m_panel, &SoundPanel::renamed, this, [this](const QString &name) { renameSound(m_selected, name); });
    connect(m_panel, &SoundPanel::pictureRequested, this, [this] { choosePicture(m_selected); });
    connect(m_panel, &SoundPanel::pictureCleared, this, [this] { setPicture(m_selected, {}); });
    connect(m_panel, &SoundPanel::fileRequested, this, [this] { showFile(m_selected); });
    connect(m_panel, &SoundPanel::trashRequested, this, [this] { removeSound(m_selected); });
    connect(m_waves, &WaveCache::ready, this, [this](const QString &path) {
        if (path == m_selected) {
            refreshPanel();
        }
    });
}

void MainWindow::refreshPanel()
{
    if (!m_panel->isVisibleTo(m_soundsPage)) {
        return;
    }
    SoundPanel::Shown shown;
    if (const Sound *sound = m_library->find(m_selected)) {
        const Player::Voice *voice = m_player->find(m_selected);
        shown.path = m_selected;
        shown.title = sound->title();
        shown.category = sound->category().isEmpty() ? SoundLibrary::rootCategoryLabel() : sound->category();
        shown.durationMs = sound->durationMs();
        shown.gainPercent = qRound(sound->gain() * 100);
        shown.key = keyOf(m_selected);
        shown.waitingForKey = m_wantsKey == m_selected;
        shown.onlyMe = voice && voice->kind == Player::Kind::Private;
        shown.imagePath = sound->imagePath();
        shown.hue = hueOf(sound->category());
        shown.wave = m_waves->get(m_selected);
    }
    m_panel->present(shown);
}

void MainWindow::connectTimeline()
{
    connect(m_timeline, &Timeline::scrubbed, this, [this](qint64 ms, bool finished) {
        const QString path = m_guest.source != PlayerBar::Source::Nothing ? m_guest.file : m_selected;
        if (const Player::Voice *voice = m_player->find(path)) {
            // What is playing is sought right through the drag.
            m_player->seek(path, ms);
            if (finished && voice->paused) {
                m_player->setPaused(path, false);
            }
        } else if (finished) {
            if (m_guest.source == PlayerBar::Source::Catalog) {
                m_player->playFromCatalog(m_guest.file, m_guest.title, m_catalog->gain());
                m_player->seek(m_guest.file, ms);
            } else if (m_guest.source == PlayerBar::Source::Nothing) {
                m_player->play(m_selected, ms);
            }
        }
    });
    connect(m_timeline, &Timeline::markActivated, this, [this](int index) {
        const Sound *sound = m_library->find(m_selected);
        if (!sound || index >= sound->cuePoints().size()) {
            return;
        }
        const qint64 from = sound->cuePoints().at(index).positionMs;
        if (m_player->find(m_selected)) {
            // Within what is sounding already. Started anew, a sound one is
            // listening to alone would have gone out to everybody.
            m_player->seek(m_selected, from);
            m_player->setPaused(m_selected, false);
        } else {
            m_player->play(m_selected, from);
        }
    });
    connect(m_timeline, &Timeline::markAdded, this, [this](qint64 ms) {
        changeSound(m_selected, [ms](Sound &sound) {
            const bool first = sound.cuePoints().isEmpty();
            sound.addCuePoint({tr("mark %1").arg(sound.cuePoints().size() + 1), ms});
            if (first) {
                // A mark on a sound that has none is nearly always put where
                // it should begin.
                sound.setDefaultCue(0);
            }
        });
    });
    connect(m_timeline, &Timeline::markMoved, this, [this](int index, qint64 ms) {
        changeSound(m_selected, [index, ms](Sound &sound) {
            sound.moveCuePoint(index, ms);
            sound.sortCuePoints();
        });
    });
    connect(m_timeline, &Timeline::markMenuRequested, this, &MainWindow::openMarkMenu);

    connect(m_bar, &PlayerBar::stopRequested, m_player, &Player::stopAll);
    connect(m_bar, &PlayerBar::stopRequested, m_speech, &Speech::cancel);
    connect(m_bar, &PlayerBar::playPauseRequested, this, &MainWindow::playShown);
    connect(m_bar, &PlayerBar::loopToggled, m_player, &Player::setLoop);
    connect(m_bar, &PlayerBar::boostToggled, this, &MainWindow::setOverdrive);
    connect(m_tape, &HazardTape::offRequested, this, [this] { setOverdrive(false); });
    connect(m_bar, &PlayerBar::voiceStopRequested, m_player, &Player::stopFile);
    connect(m_bar, &PlayerBar::voiceChosen, this, [this](const QString &path) {
        if (m_library->find(path)) {
            m_guest = {};
            select(path);
        }
    });
    connect(m_bar, &PlayerBar::gainChanged, this, [this](int percent) { setGain(m_selected, percent); });
    connect(m_bar, &PlayerBar::menuRequested, this,
            [this](const QPoint &where) { openSoundMenu(m_selected, where, true); });
    connect(m_bar, &PlayerBar::renamed, this,
            [this](const QString &name) { renameSound(m_selected, name); });
    connect(m_bar, &PlayerBar::addRequested, m_catalog, &CatalogPage::addCurrent);
}

void MainWindow::connectCatalog()
{
    m_catalog->folderFor = [this](const QString &category) { return folderOf(category); };
    m_catalog->isKnown = [this](const QString &title) {
        const auto &sounds = m_library->sounds();
        return std::any_of(sounds.begin(), sounds.end(), [&title](const Sound &sound) {
            return sound.title().compare(title, Qt::CaseInsensitive) == 0;
        });
    };
    connect(m_catalog, &CatalogPage::previewReady, this, [this](const QString &file, const QString &title) {
        m_player->playFromCatalog(file, title, m_catalog->gain());
    });
    connect(m_catalog, &CatalogPage::stopRequested, this,
            [this] { m_player->stop(Player::Kind::Catalog); });
    connect(m_catalog, &CatalogPage::gainChanged, m_player, &Player::setCatalogGain);
    connect(m_catalog, &CatalogPage::targetChanged, this, [this] {
        m_bar->setAddText(tr("Add to \"%1\"").arg(m_catalog->target()));
    });
    connect(m_catalog, &CatalogPage::addingChanged, this, &MainWindow::refreshBar);
    connect(m_catalog, &CatalogPage::added, this, [this](const QString &path, const QString &category) {
        // The library watches its folders by itself, but the tile has to be
        // there right after the press rather than after its walk.
        m_library->rescan();
        m_toast->say(tr("\"%1\" is now in \"%2\"").arg(QFileInfo(path).completeBaseName(), category),
                     tr("Show"), [this, path, category] {
            m_sidebar->setCurrentCategory(category);
            Q_EMIT m_sidebar->categoryChanged(category);
            select(path);
        });
    });
    connect(m_catalog, &CatalogPage::failed, this, [this](const QString &reason) { m_toast->say(reason); });
}

void MainWindow::restoreState()
{
    m_player->applyVolumes();
    m_grid->setStyle(m_settings->soundView() == QLatin1String("rows") ? SoundGrid::Style::Rows
                                                                      : SoundGrid::Style::Tiles);
    m_hues = m_settings->categoryHues();
    m_library->setCategoryOrder(m_settings->categoryOrder());
    if (m_settings->hasLastCategory()) {
        // An empty line is a valid choice, "all sounds", and not the same as a
        // category without a name.
        const QString last = m_settings->lastCategory();
        m_sidebar->setCurrentCategory(last.isEmpty() ? QString() : last);
    }
    refreshCategories();
    refreshGrid();
    m_bar->present({});
    onVirtualMicStatusChanged();
    welcomeNewcomers(); // those that have arrived while the program was closed

    const QByteArray geometry = m_settings->windowGeometry();
    if (!geometry.isEmpty()) {
        restoreGeometry(geometry);
    }
}

void MainWindow::arrange()
{
    const bool narrow = width() < kNarrow;
    if (m_placesRow->isHidden() == narrow) {
        m_placesRow->setVisible(narrow);
        m_sidebar->setVisible(!narrow);
        placeVolume();
        m_add->setText(narrow ? QString() : tr("Add"));
        refreshCategories();
    }
    const bool roomy = width() >= kRoomy;
    if (m_panel->isVisibleTo(m_soundsPage) != roomy) {
        m_panel->setVisible(roomy);
        refreshPanel();
    }
    m_bar->setPanelShown(roomy && m_sidebar->place() == Place::Sounds);
}

/// The overall volume goes along wherever one goes: it has to be in sight in
/// any window and on any page.
void MainWindow::placeVolume()
{
    if (m_sidebar->place() == Place::Settings) {
        m_settingsPage->setFoot(m_volume);
    } else {
        m_settingsPage->setFoot(nullptr);
        if (m_placesRow->isHidden()) {
            m_sidebar->setFoot(m_volume);
        } else {
            m_placesLayout->addWidget(m_volume);
        }
    }
    m_volume->show();
}

// ---------------------------------------------------------------------------
// The places
// ---------------------------------------------------------------------------

void MainWindow::openPlace(Place place)
{
    // A question left unanswered is withdrawn. In the settings the next key
    // would otherwise go to two things at once.
    stopAskingForKey();
    if (place != Place::Settings) {
        m_settingsPage->stopWaiting();
    }
    const Place before = m_sidebar->place();
    if (place == Place::Settings && before != Place::Settings) {
        m_cameFrom = before;
    }
    m_sidebar->setPlace(place);
    QWidget *page = m_soundsPage;
    switch (place) {
    case Place::Sounds:   break;
    case Place::Catalog:  page = m_catalog; break;
    case Place::Speech:   page = m_speechPage; break;
    case Place::Air:      page = m_airPage; break;
    case Place::Settings: break;
    }
    if (place == Place::Settings) {
        m_settingsPage->refresh();
        m_screens->show(m_settingsPage);
    } else {
        m_pages->show(page);
        m_screens->show(m_main);
    }
    if ((place == Place::Settings) != (before == Place::Settings)) {
        placeVolume();
    }
    m_toast->setLift((place == Place::Settings ? 0 : Timeline::kHeight) + m_bar->height() + 10);
    m_bar->setPanelShown(width() >= kRoomy && place == Place::Sounds);
    refreshPanel();
    setFocus();
    if (place == Place::Catalog) {
        const QString category = m_sidebar->currentCategory();
        m_catalog->setTargets(m_library->categories(),
                              category.isNull() ? SoundLibrary::rootCategoryLabel() : category);
        m_catalog->open();
    } else if (place == Place::Speech) {
        m_speechPage->takeFocus();
    }
    if (place != Place::Catalog && m_guest.source == PlayerBar::Source::Catalog) {
        // Nobody is choosing any more. Left playing, it would go on in the
        // headphones with nothing on the screen to say where from.
        m_player->stop(Player::Kind::Catalog);
        m_guest = {};
        refreshShown();
    }
    updateWatching();
    if (!m_placesRow->isHidden()) {
        refreshCategories();
    }
}

void MainWindow::updateWatching()
{
    const bool seen = isVisible() && !isMinimized();
    m_router->setWatching(seen && m_sidebar->place() == Place::Air);
    m_player->setWatched(seen);
}

// ---------------------------------------------------------------------------
// The library
// ---------------------------------------------------------------------------

QString MainWindow::folderOf(const QString &category) const
{
    return category.isEmpty() || category == SoundLibrary::rootCategoryLabel()
        ? m_library->rootPath() : m_library->rootPath() + QLatin1Char('/') + category;
}

int MainWindow::hueOf(const QString &category) const
{
    return m_hues.value(category.isEmpty() || category == SoundLibrary::rootCategoryLabel()
                            ? SoundLibrary::rootToken() : category);
}

void MainWindow::assignHues()
{
    bool changed = false;
    QStringList names = m_library->categories();
    names.replaceInStrings(SoundLibrary::rootCategoryLabel(), SoundLibrary::rootToken());
    const int count = int(Theme::now().hues.size());
    for (const QString &name : std::as_const(names)) {
        if (m_hues.contains(name)) {
            continue;
        }
        // The colour that is used least among those in sight.
        QList<int> used(count, 0);
        for (const QString &other : std::as_const(names)) {
            if (m_hues.contains(other)) {
                ++used[m_hues.value(other) % count];
            }
        }
        m_hues.insert(name, int(std::min_element(used.begin(), used.end()) - used.begin()));
        changed = true;
    }
    if (changed) {
        m_settings->setCategoryHues(m_hues);
    }
}

void MainWindow::refreshCategories()
{
    assignHues();
    const QStringList categories = m_library->categories();
    m_sidebar->setCategories(categories, SoundLibrary::rootCategoryLabel(), tr("All sounds"));
    QHash<QString, int> hues;
    for (const QString &category : categories) {
        hues.insert(category, hueOf(category));
    }
    m_sidebar->setHues(hues);
    m_panel->setCategories(categories);

    const QSignalBlocker blocker(m_places);
    m_places->clear();
    for (const QString &category : categories) {
        m_places->addItem(category, category);
    }
    m_places->addItem(tr("All sounds"), QString());
    const struct { QString name; Place place; } others[] = {
        {tr("Catalog"), Place::Catalog}, {tr("Speech"), Place::Speech},
        {tr("On air"), Place::Air}, {tr("Settings"), Place::Settings}};
    for (const auto &other : others) {
        m_places->addItem(other.name, int(other.place));
    }
    int index = int(categories.indexOf(m_sidebar->currentCategory()));
    if (m_sidebar->place() != Place::Sounds) {
        index = m_places->findData(int(m_sidebar->place()));
    } else if (m_sidebar->currentCategory().isNull()) {
        index = int(categories.size());
    }
    m_places->setCurrentIndex(index);
}

void MainWindow::refreshGrid(bool fresh)
{
    const QString category = m_sidebar->currentCategory();
    const QString query = m_search->text().trimmed();

    QList<GridItem> items;
    for (const Sound &sound : m_library->sounds()) {
        const QString own = sound.category().isEmpty() ? SoundLibrary::rootCategoryLabel()
                                                       : sound.category();
        // A search looks everywhere: somebody who types a name does not
        // remember which folder it is in, that is why they are typing.
        const bool wanted = query.isEmpty() ? category.isNull() || own == category
                                            : nameMatches(sound.title(), query);
        if (wanted) {
            items.append({sound.path(), sound.title(), sound.durationMs(), keyOf(sound.path()),
                          sound.imagePath(), hueOf(sound.category())});
        }
    }
    m_grid->setCanReorder(query.isEmpty() && !category.isNull());
    m_grid->setFooter(query.isEmpty() ? QString() : tr("Look in the catalog"));
    m_grid->setEmptyText(
        !query.isEmpty() ? tr("There is no such sound here")
        : m_library->rootPath().isEmpty() || !QDir(m_library->rootPath()).exists()
            ? tr("The sounds folder is not there: %1\nChoose another one in the settings")
                  .arg(m_library->rootPath())
            : tr("It is empty here. Drop files on the window, or find something in the catalog"));
    m_grid->setItems(items, fresh);
    m_grid->showVoices(m_player->voices());
}

void MainWindow::onLibraryChanged()
{
    refreshCategories();
    refreshGrid();
    welcomeNewcomers();

    const Sound *sound = m_library->find(m_selected);
    if (!m_selected.isEmpty() && !sound) {
        // The file is gone: its wave would be a picture of nothing.
        m_selected.clear();
        m_grid->setSelectedPath({});
    }
    m_inTimeline.clear();
    refreshShown();
    m_catalog->updateRows();
}

void MainWindow::onPathsMoved(const QHash<QString, QString> &moved)
{
    m_selected = moved.value(m_selected, m_selected);
    m_wantsKey = moved.value(m_wantsKey, m_wantsKey);
    for (QString &path : m_toLevel) {
        path = moved.value(path, path);
    }
    m_player->followMoves(moved);
    m_grid->followMoves(moved);
    m_waves->followMoves(moved);

    // A key is bound to a path. Without moving it, the binding would be left
    // hanging on a file that does not exist and silently stop working.
    const QString prefix = QString::fromLatin1(kSoundActionPrefix);
    QHash<QString, QString> bindings = m_settings->hotkeyBindings();
    bool changed = false;
    for (auto it = moved.constBegin(); it != moved.constEnd(); ++it) {
        const QString combo = bindings.take(prefix + it.key());
        if (!combo.isEmpty()) {
            bindings.insert(prefix + it.value(), combo);
            changed = true;
        }
    }
    if (changed) {
        m_settings->setHotkeyBindings(bindings);
    }
}

void MainWindow::importFiles(const QStringList &files, const QString &category)
{
    if (files.isEmpty()) {
        return;
    }
    const bool root = category.isEmpty() || category == SoundLibrary::rootCategoryLabel();
    const QStringList added = m_library->importFiles(files, root ? QString() : category);
    const QString where = root ? SoundLibrary::rootCategoryLabel() : category;
    if (added.isEmpty()) {
        m_toast->say(tr("None of these files is a sound"));
    } else if (added.size() == 1) {
        m_toast->say(tr("\"%1\" is now in \"%2\"")
                         .arg(QFileInfo(added.first()).completeBaseName(), where));
        select(added.first());
    } else {
        m_toast->say(tr("%n sound(s) added to \"%1\"", nullptr, int(added.size())).arg(where));
    }
}

bool MainWindow::moveSoundTo(QString path, const QString &category)
{
    const Sound *sound = m_library->find(path);
    const QString target = category == SoundLibrary::rootCategoryLabel() ? QString() : category;
    if (!sound || sound->category() == target) {
        return false; // it is there already
    }
    const QString title = sound->title();
    const QString from = sound->category().isEmpty() ? SoundLibrary::rootCategoryLabel()
                                                     : sound->category();
    const QString file = QFileInfo(path).fileName();
    if (!m_library->moveToCategory(m_library->indexOfPath(path), target)) {
        m_toast->say(tr("\"%1\" already has a file with that name").arg(category));
        return false;
    }
    const QString now = folderOf(category) + QLatin1Char('/') + file;
    m_toast->say(tr("\"%1\" is now in \"%2\"").arg(title, category), tr("Undo"),
                 [this, now, from] { moveSoundTo(now, from); });
    return true;
}

void MainWindow::renameSound(QString path, const QString &name)
{
    QString error;
    if (!m_library->renameSound(m_library->indexOfPath(path), name, &error) && !error.isEmpty()) {
        m_toast->say(error);
    }
}

void MainWindow::removeSound(QString path)
{
    const Sound *sound = m_library->find(path);
    if (!sound) {
        return;
    }
    const QString title = sound->title();
    m_player->stopFile(path);
    m_decoder->forget(path.toStdString());
    const QString trashed = m_library->moveToTrash(m_library->indexOfPath(path));
    if (trashed.isEmpty()) {
        m_toast->say(tr("\"%1\" could not be moved to the trash").arg(title));
        return;
    }
    m_toast->say(tr("\"%1\" is in the trash").arg(title), tr("Undo"), [this, trashed, path, title] {
        if (m_library->putBack(trashed, path)) {
            select(path);
        } else {
            m_toast->say(tr("\"%1\" could not be put back").arg(title));
        }
    });
}

void MainWindow::changeSound(QString path, const std::function<void(Sound &)> &change)
{
    Sound *sound = m_library->find(path);
    if (!sound) {
        return;
    }
    change(*sound);
    m_library->saveSoon();
    if (path == m_selected && m_guest.source == PlayerBar::Source::Nothing) {
        m_timeline->updateSound(*sound);
    }
}

void MainWindow::setGain(QString path, int percent)
{
    Sound *sound = m_library->find(path);
    if (!sound || qRound(sound->gain() * 100) == percent) {
        return;
    }
    sound->setGain(float(percent) / 100);
    m_library->saveSoon();
    m_player->followGain(path);
    refreshBar();
    refreshPanel();
}

void MainWindow::welcomeNewcomers()
{
    const QStringList newcomers = m_library->takeNewcomers();
    if (m_settings->levelNewSounds()) {
        m_toLevel += newcomers;
        levelNewcomers();
    }
}

void MainWindow::levelNewcomers()
{
    if (m_toLevel.isEmpty()) {
        return;
    }
    // The neighbours have to be measured first, or the first of a batch would
    // be levelled by nothing at all.
    for (const QString &path : std::as_const(m_toLevel)) {
        m_waves->get(path);
    }
    if (m_waves->isBusy()) {
        return; // ready() brings us back here
    }

    const QStringList batch = m_toLevel;
    m_toLevel.clear();
    for (const QString &path : batch) {
        Sound *sound = m_library->find(path);
        const WaveThumbPtr wave = m_waves->get(path);
        if (!sound || !wave || wave->lufs < -70) {
            continue;
        }
        if (std::abs(sound->gain() - 1.0f) > 0.005f) {
            continue; // the hand has been quicker, and it knows better
        }
        // Where the hand of the owner has put the others: first those of the
        // same category, music is usually kept quieter than shouts.
        std::vector<double> near;
        std::vector<double> all;
        for (const Sound &other : m_library->sounds()) {
            if (batch.contains(other.path()) || other.gain() <= 0
                || std::abs(other.gain() - 1.0f) < 0.005f) {
                continue; // nobody has set this one
            }
            const WaveThumbPtr known = m_waves->get(other.path());
            if (!known || known->lufs < -70) {
                continue;
            }
            const double level = known->lufs + 20 * std::log10(other.gain());
            all.push_back(level);
            if (other.category() == sound->category()) {
                near.push_back(level);
            }
        }
        std::vector<double> &guide = near.size() >= 4 ? near : all;
        double target = kUsualLufs;
        if (guide.size() >= 4) {
            std::nth_element(guide.begin(), guide.begin() + long(guide.size() / 2), guide.end());
            target = guide[guide.size() / 2];
        }
        const int percent = std::clamp(int(std::lround(std::pow(10, (target - wave->lufs) / 20) * 100)),
                                       kMinGainPercent, kMaxGainPercent);
        setGain(path, percent);
    }
}

// ---------------------------------------------------------------------------
// What is in the timeline
// ---------------------------------------------------------------------------

void MainWindow::select(QString path)
{
    if (!m_library->find(path)) {
        return;
    }
    m_selected = path;
    m_grid->setSelectedPath(path);
    // Somebody has turned to a sound of theirs: what was a guest leaves,
    // unless it is still being heard.
    if (m_guest.source != PlayerBar::Source::Nothing && !m_player->find(m_guest.file)) {
        m_guest = {};
    } else if (m_guest.source == PlayerBar::Source::Phrase) {
        m_guest = {};
    }
    refreshShown();
}

void MainWindow::refreshShown()
{
    refreshPanel();
    if (m_guest.source != PlayerBar::Source::Nothing) {
        const QString id = QStringLiteral("guest:%1:%2").arg(m_guest.file).arg(quintptr(m_guest.data.get()));
        if (m_inTimeline != id) {
            m_inTimeline = id;
            m_timeline->setRecording(id, m_guest.data,
                                     m_guest.source == PlayerBar::Source::Phrase
                                         ? Theme::hue(4) : Theme::now().mute);
        }
        refreshBar();
        return;
    }

    const Sound *sound = m_library->find(m_selected);
    if (!sound) {
        if (!m_inTimeline.isEmpty() || !m_selected.isEmpty()) {
            m_inTimeline.clear();
        }
        m_timeline->clear();
        refreshBar();
        return;
    }
    if (m_inTimeline != m_selected) {
        m_inTimeline = m_selected;
        // Decoded in advance: by the time it is started the sound is in memory.
        const AudioDataPtr data = m_decoder->acquire(m_selected.toStdString());
        m_timeline->setSound(*sound, data, Theme::hue(hueOf(sound->category())));
    }
    refreshBar();
}

void MainWindow::refreshBar()
{
    PlayerBar::Shown shown;
    const Player::Voice *voice = nullptr;
    if (m_guest.source != PlayerBar::Source::Nothing) {
        shown.source = m_guest.source;
        shown.name = m_guest.title;
        shown.durationMs = m_guest.data ? m_guest.data->durationMs() : 0;
        shown.adding = m_catalog->isCurrentComing()  ? PlayerBar::Shown::Adding::Coming
                     : m_catalog->isCurrentAdded() ? PlayerBar::Shown::Adding::Done
                                                   : PlayerBar::Shown::Adding::Can;
        voice = m_player->find(m_guest.file);
    } else if (const Sound *sound = m_library->find(m_selected)) {
        shown.source = PlayerBar::Source::Library;
        shown.name = sound->title();
        shown.durationMs = m_timeline->durationMs() > 0 ? m_timeline->durationMs() : sound->durationMs();
        shown.gainPercent = qRound(sound->gain() * 100);
        voice = m_player->find(m_selected);
    }
    if (voice) {
        shown.positionMs = voice->positionMs;
        shown.paused = voice->paused;
        shown.onlyMe = !voice->isHeardByOthers();
    }
    m_timeline->setPrivate(shown.onlyMe);
    m_timeline->setPosition(shown.positionMs);
    m_timeline->setEchoes(voice ? m_player->echoesOf(voice->path) : QList<qint64>());
    m_bar->present(shown);
}

void MainWindow::followPlayer()
{
    // Whatever has been started last is what one wants to see. A repeat is not
    // a start: it must not take the timeline back from a sound that has been
    // turned to in the meantime.
    const Player::Voice *latest = nullptr;
    for (const Player::Voice &voice : m_player->voices()) {
        if (!latest || voice.turn > latest->turn) {
            latest = &voice;
        }
    }
    if (latest && latest->turn > m_seenTurn) {
        m_seenTurn = latest->turn;
        if (latest->kind == Player::Kind::Phrase || latest->kind == Player::Kind::Catalog) {
            m_guest = {latest->kind == Player::Kind::Phrase ? PlayerBar::Source::Phrase
                                                            : PlayerBar::Source::Catalog,
                       latest->path, latest->title, latest->data};
        } else {
            m_guest = {};
            m_selected = latest->path;
            m_grid->setSelectedPath(latest->path);
        }
        refreshShown();
    }

    // A phrase leaves the timeline when it is over; a catalog sound stays, to
    // be heard again or added.
    if (m_guest.source == PlayerBar::Source::Phrase && !m_player->find(m_guest.file)) {
        m_guest = {};
        refreshShown();
    }
    QStringList phrases;
    const Player::Voice *preview = nullptr;
    QList<PlayerBar::Sounding> sounding;
    for (const Player::Voice &voice : m_player->voices()) {
        if (voice.kind == Player::Kind::Phrase) {
            phrases << voice.title;
        } else if (voice.kind == Player::Kind::Catalog) {
            preview = &voice;
        }
        const auto same = std::find_if(sounding.begin(), sounding.end(),
            [&voice](const PlayerBar::Sounding &one) { return one.path == voice.path; });
        if (same != sounding.end()) {
            ++same->copies;
            continue;
        }
        const Sound *sound = m_library->find(voice.path);
        sounding.append({voice.path, sound ? sound->title() : voice.title, 1, !voice.isHeardByOthers()});
    }
    m_speechPage->setSpeaking(phrases);
    m_catalog->setPlaying(preview ? preview->path : QString());

    m_bar->setSounding(sounding);
    refreshPanel();
    const auto &voices = m_player->voices();
    if (std::all_of(voices.begin(), voices.end(), [](const Player::Voice &voice) { return voice.paused; })) {
        stopBurning(); // nothing moves, and no level will come any more
    }
    m_bar->setLoop(m_player->loop());
    m_bar->setBoost(m_player->boost());
    m_grid->showVoices(m_player->voices());
    refreshBar();
}

void MainWindow::playShown()
{
    const bool guest = m_guest.source != PlayerBar::Source::Nothing;
    const QString path = guest ? m_guest.file : m_selected;
    if (const Player::Voice *voice = m_player->find(path)) {
        m_player->setPaused(path, !voice->paused);
    } else if (m_guest.source == PlayerBar::Source::Catalog) {
        m_player->playFromCatalog(m_guest.file, m_guest.title, m_catalog->gain());
    } else if (!guest && !path.isEmpty()) {
        m_player->play(path);
    }
}

// ---------------------------------------------------------------------------
// Menus
// ---------------------------------------------------------------------------

void MainWindow::openSoundMenu(QString path, const QPoint &globalPos, bool above)
{
    const Sound *sound = m_library->find(path);
    if (!sound) {
        return;
    }
    QMenu menu(this);
    menu.setAttribute(Qt::WA_TranslucentBackground);
    menu.setFont(Theme::text(16));

    const auto icon = [](Icon which) { return Icons::icon(which, Theme::now().mute); };
    // The volume only where the bar has no room for it. Two sliders for one
    // thing side by side make one look for the difference between them.
    if (!m_bar->showsVolume() && !m_panel->isVisible()) {
        auto *row = new QWidget(&menu);
        auto *layout = new QHBoxLayout(row);
        layout->setContentsMargins(12, 6, 12, 8);
        layout->setSpacing(10);
        auto *sign = new QLabel(row);
        sign->setPixmap(Icons::pixmap(Icon::Volume, 20, Theme::now().mute, devicePixelRatioF()));
        layout->addWidget(sign);
        auto *slider = new Slider(0, kMaxGainPercent, 100, tr("The volume of this sound"), row);
        slider->setMinimumWidth(130);
        slider->setValue(qRound(sound->gain() * 100));
        layout->addWidget(slider, 1);
        auto *value = new Label(QStringLiteral("%1 %").arg(slider->value()), row);
        value->setFont(Theme::text(15));
        value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        value->setFixedWidth(50);
        layout->addWidget(value);
        // By path from here on: the menu runs a loop of its own, and the folder
        // may change under it.
        connect(slider, &QAbstractSlider::valueChanged, this, [this, path, value](int percent) {
            value->setText(QStringLiteral("%1 %").arg(percent));
            setGain(path, percent);
        });
        auto *action = new QWidgetAction(&menu);
        action->setDefaultWidget(row);
        menu.addAction(action);
    }

    menu.addAction(icon(Icon::Ear), tr("Listen in the headphones only"), this, [this, path] { m_player->playPrivately(path); });
    menu.addSeparator();
    const QString key = keyOf(path);
    menu.addAction(icon(Icon::Key), key.isEmpty() ? tr("Give it a key…") : tr("Key: %1…").arg(key), this,
                   [this, path] { askForKey(path); });
    menu.addAction(icon(Icon::Pen), tr("Rename"), this, [this, path] {
        select(path);
        m_guest = {};
        refreshShown();
        renameHere();
    });
    QMenu *into = menu.addMenu(icon(Icon::Folder), tr("Category"));
    into->setAttribute(Qt::WA_TranslucentBackground);
    const QString own = sound->category().isEmpty() ? SoundLibrary::rootCategoryLabel()
                                                    : sound->category();
    for (const QString &category : m_library->categories()) {
        // An ampersand in a menu marks a key: "R&B" would read "RB".
        QAction *choice = into->addAction(QString(category).replace(QLatin1Char('&'), QStringLiteral("&&")),
                                          this, [this, path, category] { moveSoundTo(path, category); });
        if (category == own) {
            choice->setIcon(Icons::icon(Icon::Check, Theme::now().text));
            choice->setEnabled(false);
        }
    }
    menu.addAction(icon(Icon::Picture), tr("Picture…"), this, [this, path] { choosePicture(path); });
    if (!sound->imagePath().isEmpty()) {
        menu.addAction(icon(Icon::Close), tr("Take the picture away"), this, [this, path] { setPicture(path, {}); });
    }
    menu.addAction(icon(Icon::Search), tr("Show the file"), this, [this, path] { showFile(path); });
    menu.addSeparator();
    menu.addAction(icon(Icon::Trash), tr("Move to the trash"), this, [this, path] { removeSound(path); });
    // From the bar it opens upwards and towards the middle: the button is in
    // the corner, and below it the window ends.
    const QSize size = menu.sizeHint();
    menu.exec(above ? globalPos - QPoint(size.width(), size.height() + 6) : globalPos);
}

void MainWindow::renameHere()
{
    if (m_panel->isVisible()) {
        m_panel->beginRename();
    } else {
        m_bar->beginRename();
    }
}

void MainWindow::listenAlone(QString path)
{
    const Player::Voice *voice = m_player->find(path);
    if (voice && voice->kind == Player::Kind::Private) {
        m_player->stop(Player::Kind::Private);
    } else {
        m_player->playPrivately(path);
    }
}

void MainWindow::setPicture(QString path, const QString &file)
{
    changeSound(path, [&file](Sound &sound) { sound.setImagePath(file); });
    m_grid->updateImage(path, file);
    refreshPanel();
}

void MainWindow::choosePicture(QString path)
{
    const QString file = QFileDialog::getOpenFileName(
        this, tr("A picture for the sound"), QDir::homePath(),
        tr("Pictures (*.png *.jpg *.jpeg *.webp *.gif *.bmp);;All files (*)"));
    if (!file.isEmpty()) {
        setPicture(path, file);
    }
}

void MainWindow::showFile(QString path)
{
    // The file manager is asked to select it: in a folder of seventy files
    // "somewhere in here" is not an answer. Not every desktop has one that
    // understands; there the folder has to do.
    QDBusMessage show = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.FileManager1"),
        QStringLiteral("/org/freedesktop/FileManager1"),
        QStringLiteral("org.freedesktop.FileManager1"), QStringLiteral("ShowItems"));
    show << QStringList{QUrl::fromLocalFile(path).toString(QUrl::FullyEncoded)} << QString();
    auto *answer = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(show), qApp);
    connect(answer, &QDBusPendingCallWatcher::finished, answer, [answer, path] {
        if (answer->isError()) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).path()));
        }
        answer->deleteLater();
    });
}

void MainWindow::openMarkMenu(int index, const QPoint &globalPos)
{
    const Sound *sound = m_library->find(m_selected);
    if (!sound || index < 0 || index >= sound->cuePoints().size()) {
        return;
    }
    const QString path = m_selected;
    const bool first = sound->defaultCue() == index;
    QMenu menu(this);
    menu.setAttribute(Qt::WA_TranslucentBackground);
    menu.setFont(Theme::text(16));

    auto *row = new QWidget(&menu);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(8, 4, 8, 6);
    auto *name = new QLineEdit(sound->cuePoints().at(index).name, row);
    name->setMinimumWidth(200);
    name->setAccessibleName(tr("The name of the mark"));
    layout->addWidget(name);
    const auto keep = [this, path, index, name] {
        const QString text = name->text().trimmed();
        changeSound(path, [&](Sound &s) {
            if (!text.isEmpty()) {
                s.renameCuePoint(index, text);
            }
        });
    };
    connect(name, &QLineEdit::textEdited, this, keep);
    connect(name, &QLineEdit::returnPressed, &menu, &QMenu::close);
    auto *field = new QWidgetAction(&menu);
    field->setDefaultWidget(row);
    menu.addAction(field);

    QAction *start = menu.addAction(tr("The sound begins here"), this, [this, path, index, first] {
        changeSound(path, [index, first](Sound &s) { s.setDefaultCue(first ? -1 : index); });
    });
    if (first) {
        start->setIcon(Icons::icon(Icon::Check, Theme::now().text));
    }
    menu.addAction(tr("Take the mark away"), this, [this, path, index] {
        changeSound(path, [index](Sound &s) { s.removeCuePoint(index); });
    });
    QMetaObject::invokeMethod(name, [name] { name->setFocus(); name->selectAll(); }, Qt::QueuedConnection);
    menu.exec(globalPos);
}

// ---------------------------------------------------------------------------
// The keys
// ---------------------------------------------------------------------------

void MainWindow::registerShortcuts()
{
    connect(m_hotkeys, &HotkeyClient::activated, this, &MainWindow::onShortcutActivated);
    connect(m_hotkeys, &HotkeyClient::keyLearned, this, [this](int code, int mods) {
        m_keyGiven.start();
        if (m_wantsKey.isEmpty()) {
            return; // the settings are asking, not us
        }
        const QString path = m_wantsKey;
        m_wantsKey.clear();
        const Sound *sound = m_library->find(path);
        if (!sound) {
            return;
        }
        const QHash<QString, QString> before = m_settings->hotkeyBindings();
        const QString lost = m_settings->bindKey(QString::fromLatin1(kSoundActionPrefix) + path,
                                                 comboToString(code, mods));
        const QString key = comboName(code, mods);
        const Sound *other = m_library->find(lost.mid(qstrlen(kSoundActionPrefix)));
        m_toast->say(other ? tr("%1 plays \"%2\", it used to play \"%3\"")
                                 .arg(key, sound->title(), other->title())
                           : tr("%1 plays \"%2\"").arg(key, sound->title()),
                     tr("Undo"), [this, before] { m_settings->setHotkeyBindings(before); });
    });
    connect(m_hotkeys, &HotkeyClient::learnTimedOut, this, &MainWindow::stopAskingForKey);
    connect(m_hotkeys, &HotkeyClient::disconnected, this, [this] {
        // There is nobody left to answer, and while an answer is awaited the
        // window lets no other key through.
        if (!m_wantsKey.isEmpty()) {
            stopAskingForKey();
            m_toast->say(tr("The key service does not answer"));
        }
    });
    m_hotkeys->start();
    applyKeys();
}

QString MainWindow::keyOf(const QString &path) const
{
    const QString combo =
        m_settings->hotkeyBindings().value(QString::fromLatin1(kSoundActionPrefix) + path);
    int code = 0;
    int mods = 0;
    return !combo.isEmpty() && parseCombo(combo, &code, &mods) ? comboName(code, mods) : QString();
}

void MainWindow::applyKeys()
{
    const QHash<QString, QString> bindings = m_settings->hotkeyBindings();
    m_hotkeys->setNumpadNeedsNumLock(m_settings->numpadNeedsNumLock());
    m_hotkeys->setBindings(bindings);

    int code = 0;
    int mods = 0;
    const QString stop = bindings.value(QString::fromLatin1(kStopAll));
    m_bar->setStopKey(!stop.isEmpty() && parseCombo(stop, &code, &mods) ? comboName(code, mods)
                                                                        : QString());

    // Sounds with keys are decoded in advance. They are started without being
    // selected first, and the first press used to wait for the disk: 35 ms
    // against nothing.
    const QString prefix = QString::fromLatin1(kSoundActionPrefix);
    for (auto it = bindings.constBegin(); it != bindings.constEnd(); ++it) {
        const QString path = it.key().startsWith(prefix) ? it.key().mid(prefix.size()) : QString();
        if (!path.isEmpty() && m_library->indexOfPath(path) >= 0) {
            m_decoder->preload(path.toStdString());
        }
    }
    for (const QString &path : m_grid->order()) {
        m_grid->updateKey(path, keyOf(path));
    }
    refreshPanel();
}

void MainWindow::askForKey(QString path)
{
    const Sound *sound = m_library->find(path);
    if (!sound) {
        return;
    }
    if (!m_hotkeys->isConnected()) {
        m_toast->say(tr("The key service does not answer"), tr("Settings"),
                     [this] { openPlace(Place::Settings); });
        return;
    }
    stopAskingForKey();
    m_wantsKey = path;
    setFocus(); // a letter pressed in answer must not land in the search
    const bool has = !keyOf(path).isEmpty();
    m_toast->ask(tr("Press a key for \"%1\"").arg(sound->title()),
                 has ? tr("Take the key away") : tr("Cancel"), [this, path, has] {
        stopAskingForKey();
        if (has) {
            m_settings->bindKey(QString::fromLatin1(kSoundActionPrefix) + path, {});
        }
    });
    m_hotkeys->learnKey();
    refreshPanel();
}

void MainWindow::stopAskingForKey()
{
    if (!m_wantsKey.isEmpty()) {
        m_wantsKey.clear();
        m_hotkeys->cancelLearn();
        m_toast->dismiss();
        refreshPanel();
    }
}

void MainWindow::onShortcutActivated(const QString &id)
{
    if (!m_wantsKey.isEmpty() || m_settingsPage->isWaitingForKey()) {
        return; // this press is the answer to a question
    }
    const QString prefix = QString::fromLatin1(kSoundActionPrefix);
    if (id.startsWith(prefix)) {
        // The sound may have been deleted while the key stayed. Not a word
        // about it: a message in the middle of a game is the worst thing that
        // could be done here.
        m_player->play(id.mid(prefix.size()));
    } else if (id == QLatin1String(kStopAll)) {
        m_player->stopAll();
        m_speech->cancel();
    } else if (id == QLatin1String(kPause)) {
        m_player->togglePauseAll();
    }
}

void MainWindow::keyPressEvent(QKeyEvent *event)
{
    const bool plain = !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier));
    const bool sounds = m_sidebar->place() == Place::Sounds;

    // While a key is being asked for, a press is the answer and nothing else:
    // Delete would otherwise be bound and take the selected sound to the trash
    // in one go. The service and the window learn of the press separately, in
    // either order, hence the moment afterwards.
    const bool asking = !m_wantsKey.isEmpty() || m_settingsPage->isWaitingForKey();
    if (event->key() != Qt::Key_Escape
        && (asking || (m_keyGiven.isValid() && m_keyGiven.elapsed() < 400))) {
        return;
    }

    if (event->matches(QKeySequence::Find)) {
        QLineEdit *field = m_sidebar->place() == Place::Catalog ? m_catalog->field() : m_search;
        if (field == m_search) {
            openPlace(Place::Sounds);
        }
        field->setFocus();
        field->selectAll();
        return;
    }
    // A key that is held down repeats itself thirty times a second. That is good
    // for walking over the sounds and for nothing else here.
    const bool walks = event->key() == Qt::Key_Up || event->key() == Qt::Key_Down
                    || event->key() == Qt::Key_Left || event->key() == Qt::Key_Right;
    if (event->isAutoRepeat() && !walks) {
        return;
    }
    switch (event->key()) {
    case Qt::Key_Escape:
        if (asking) {
            stopAskingForKey();
            m_settingsPage->stopWaiting();
        } else if (m_sidebar->place() == Place::Settings) {
            openPlace(m_cameFrom);
        } else if (sounds && !m_search->text().isEmpty()) {
            m_search->clear();
            setFocus();
        } else {
            m_player->stopAll();
            m_speech->cancel();
        }
        return;
    case Qt::Key_Space:
        playShown();
        return;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (sounds && !m_selected.isEmpty()) {
            m_player->play(m_selected);
        }
        return;
    case Qt::Key_F2:
        if (!m_selected.isEmpty()) {
            renameHere();
        }
        return;
    case Qt::Key_Delete:
        if (sounds && plain) {
            removeSound(m_selected);
        }
        return;
    default:
        break;
    }
    if (sounds && plain && m_grid->stepSelection(event->key())) {
        m_stepped = true;
        return;
    }
    // Letters go into the search from anywhere. The digits of the numeric
    // keypad do not: sounds are on them, and they reach us as well.
    const QString text = event->text();
    if (plain && !(event->modifiers() & Qt::KeypadModifier) && !text.isEmpty() && text.at(0).isPrint()
        && !text.at(0).isSpace() && (sounds || m_sidebar->place() == Place::Catalog)) {
        QLineEdit *field = sounds ? m_search : m_catalog->field();
        field->setFocus();
        field->setText(field->text() + text);
        return;
    }
    QMainWindow::keyPressEvent(event);
}

// ---------------------------------------------------------------------------
// The rest
// ---------------------------------------------------------------------------

void MainWindow::changeLook(const std::function<void()> &change, bool finished)
{
    if (!finished) {
        // A colour is being dragged about: every step is shown, and the rest
        // waits until it has been let go.
        change();
        Theme::repaint();
        return;
    }
    // The old picture dissolves over the new one: a change of every colour at
    // once is otherwise a flash.
    auto *old = new Dissolve(centralWidget());
    change();
    Theme::apply(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    old->start(260);
    Icons::publish();
}

void MainWindow::setOverdrive(bool on)
{
    if (m_player->boost() == on) {
        return;
    }
    // First the ears, then the eyes: drawing the window twice takes a moment.
    m_player->setBoost(on);
    auto *blast = new Blast(centralWidget());
    Theme::setNuclear(on);
    m_tape->setVisible(on);
    stopBurning();
    Theme::apply(*qobject_cast<QApplication *>(QCoreApplication::instance()));
    centralWidget()->layout()->activate();
    blast->start(m_bar->mapTo(centralWidget(), m_bar->boostCentre()), on);
}

void MainWindow::burn(qreal level)
{
    if (level > 0) {
        m_tape->advance(level);
    }
    for (Glow *glow : m_glow) {
        glow->setLevel(level);
    }
}

void MainWindow::stopBurning()
{
    for (Glow *glow : m_glow) {
        glow->putOut();
    }
}

void MainWindow::onVirtualMicStatusChanged()
{
    const VirtualMic::Status status = m_virtualMic->lastStatus();
    if (status == VirtualMic::Status::Unknown) {
        return; // a few milliseconds at the start; the answer is on its way
    }
    m_engine->setMicOutputEnabled(status == VirtualMic::Status::Ready
                               || status == VirtualMic::Status::NoPassthrough);
    const bool good = status == VirtualMic::Status::Ready;
    if (!good) {
        m_troubleText->setText(VirtualMic::describe(status));
    }
    m_trouble->setVisible(!good);
}

void MainWindow::buildTray()
{
    m_tray = new TrayIcon(this);
    connect(m_tray, &TrayIcon::openRequested, this, &MainWindow::reveal);
    connect(m_tray, &TrayIcon::toggleRequested, this, [this] {
        if (isVisible() && !isMinimized() && isActiveWindow()) {
            close();
        } else {
            reveal();
        }
    });
    connect(m_tray, &TrayIcon::stopRequested, this, [this] {
        m_player->stopAll();
        m_speech->cancel();
    });
    connect(m_tray, &TrayIcon::relayRequested, this, [this](bool on) {
        if (on && !m_router->hasLast()) {
            // Nothing has ever been chosen, so there is nothing to bring back.
            reveal();
            openPlace(Place::Air);
        } else {
            m_router->setEnabled(on);
        }
        // Asked back rather than assumed: it may have refused.
        m_tray->setOnAir(m_router->isEnabled());
    });
    connect(m_router, &BroadcastRouter::enabledChanged, m_tray, &TrayIcon::setOnAir);
    connect(m_tray, &TrayIcon::catalogRequested, this, [this] {
        reveal();
        openPlace(Place::Catalog);
    });
    connect(m_tray, &TrayIcon::settingsRequested, this, [this] {
        reveal();
        openPlace(Place::Settings);
    });
    connect(m_tray, &TrayIcon::updateCheckRequested, this, &MainWindow::checkForUpdates);
    connect(m_tray, &TrayIcon::quitRequested, this, &MainWindow::quit);
}

void MainWindow::checkForUpdates()
{
    if (!m_updates) {
        m_updates = new UpdateChecker(this);
        // Over the window if there is one to be over; a box on top of a hidden
        // window would be hidden with it.
        const auto host = [this]() -> QWidget * { return isVisible() ? this : nullptr; };
        const auto done = [this] { m_settingsPage->setCheckingForUpdates(false); };
        // With the window open a line at the bottom is enough. From the tray
        // there is no window to show it in.
        const auto tell = [this, host](const QString &text) {
            if (isVisible()) {
                m_toast->say(text);
            } else {
                QMessageBox::information(host(), tr("Pipecast updates"), text);
            }
        };
        connect(m_updates, &UpdateChecker::upToDate, this, [done, tell] {
            done();
            tell(tr("Version %1 is the latest one").arg(UpdateChecker::currentVersion()));
        });
        connect(m_updates, &UpdateChecker::noReleases, this, [done, tell] {
            done();
            tell(tr("Nothing has been released yet. This is version %1")
                     .arg(UpdateChecker::currentVersion()));
        });
        connect(m_updates, &UpdateChecker::failed, this, [done, tell](const QString &reason) {
            done();
            tell(tr("Could not find out whether there is a new version: %1").arg(reason));
        });
        connect(m_updates, &UpdateChecker::updateAvailable, this, [host, done](const QString &version) {
            done();
            const QString news = tr("Version %1 is out. This is version %2.")
                                     .arg(version, UpdateChecker::currentVersion());
            if (UpdateChecker::installedByPackage()) {
                QMessageBox::information(host(), tr("Pipecast updates"),
                    news + QStringLiteral("\n\n") + tr("It will arrive together with the system updates."));
                return;
            }
            const auto answer = QMessageBox::question(host(), tr("Pipecast updates"),
                news + QStringLiteral("\n\n") + tr("Open the download page?"),
                QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes);
            if (answer == QMessageBox::Yes) {
                QDesktopServices::openUrl(UpdateChecker::releasePage());
            }
        });
    }
    m_settingsPage->setCheckingForUpdates(true);
    m_updates->check();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    m_library->save();
    m_settings->setWindowGeometry(saveGeometry());

    if (!m_quitting && m_settings->keepInTray() && TrayIcon::isAvailable()) {
        event->ignore();
        hide();
        // Said once. A program that stays when it was told to close has to
        // explain itself, but not every time.
        if (!m_settings->trayNoticeShown()) {
            m_settings->setTrayNoticeShown(true);
            m_tray->showNotice(tr("Pipecast is still running"),
                tr("The keys and the programs on the air go on working. To end the program, "
                   "choose \"Quit\" in the menu of the icon in the tray."));
        }
        return;
    }
    QMainWindow::closeEvent(event);
    quit();
}

void MainWindow::showEvent(QShowEvent *event)
{
    QMainWindow::showEvent(event);
    updateWatching();
}

void MainWindow::hideEvent(QHideEvent *event)
{
    QMainWindow::hideEvent(event);
    updateWatching();
    // With the window gone nobody remembers the question, and the first key
    // pressed in a game would have become the answer.
    stopAskingForKey();
    m_settingsPage->stopWaiting();
}

void MainWindow::changeEvent(QEvent *event)
{
    QMainWindow::changeEvent(event);
    if (event->type() == QEvent::WindowStateChange) {
        updateWatching();
    }
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    arrange();
}

void MainWindow::reveal()
{
    show();
    setWindowState(windowState() & ~Qt::WindowMinimized);
    // A dialog that is open goes on top: the window under it does not answer.
    QWidget *top = QApplication::activeModalWidget();
    if (!top) {
        top = this;
    }
    top->raise();
    top->activateWindow();
}

void MainWindow::quit()
{
    if (m_quitting) {
        return;
    }
    // First the flag: quit() begins by closing every window, and one that
    // answers "I would rather go into the tray" cancels it.
    m_quitting = true;
    QCoreApplication::quit();
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls()) {
        event->acceptProposedAction();
    }
}

void MainWindow::dropEvent(QDropEvent *event)
{
    QStringList files;
    for (const QUrl &url : event->mimeData()->urls()) {
        if (url.isLocalFile()) {
            files.append(url.toLocalFile());
        }
    }
    event->acceptProposedAction();
    importFiles(files, m_sidebar->currentCategory());
}

} // namespace sp
