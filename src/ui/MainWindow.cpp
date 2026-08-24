#include "ui/MainWindow.h"

#include "audio/AudioEngine.h"
#include "audio/DecodeManager.h"
#include "audio/VirtualMic.h"
#include "core/Settings.h"
#include "core/SoundLibrary.h"
#include "input/HotkeyClient.h"
#include "input/KeyNames.h"
#include "ui/ShortcutsPage.h"
#include "audio/BroadcastRouter.h"
#include "audio/Speech.h"
#include "ui/BroadcastPage.h"
#include "ui/CatalogWindow.h"
#include "ui/CategoryBar.h"
#include "ui/ClickableSlider.h"
#include "ui/SettingsDialog.h"
#include "ui/SoundGrid.h"
#include "ui/TimeFormat.h"
#include "ui/VolumePanel.h"
#include "ui/WaveformWidget.h"

#include <QCloseEvent>
#include <QDesktopServices>
#include <QDateTime>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QComboBox>
#include <QLineEdit>
#include <QMessageBox>
#include <QMimeData>
#include <QShortcut>
#include <QGraphicsOpacityEffect>
#include <QPropertyAnimation>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>

namespace sp {
namespace {

constexpr const char *kShortcutStopAll   = "stop-all";
constexpr const char *kShortcutPause     = "pause-resume";
constexpr const char *kShortcutPlayFirst = "play-selected";

/// How often the cursor is moved along the waveform. At 60 ms the eye
/// already sees it as smooth, while the processor sleeps.
constexpr int kTickIntervalMs = 60;

/// The limits of a sound's own volume.
constexpr int kMinGainPercent = 7;
constexpr int kMaxGainPercent = 200;

QToolButton *toolButton(const QString &icon, const QString &tip, QWidget *parent,
                        const QString &fallbackText = {})
{
    auto *button = new QToolButton(parent);
    button->setToolTip(tip);
    button->setAutoRaise(true);
    button->setIconSize({20, 20});

    // If the theme has no such icon, a button with no text turns into an
    // empty rectangle — it simply cannot be seen. That already happened
    // with "cast", which does not exist in Breeze. So a caption is
    // mandatory as a fallback.
    const QIcon themed = QIcon::fromTheme(icon);
    if (themed.isNull()) {
        button->setText(fallbackText.isEmpty() ? tip : fallbackText);
        button->setToolButtonStyle(Qt::ToolButtonTextOnly);
    } else {
        button->setIcon(themed);
    }
    return button;
}

} // namespace

MainWindow::MainWindow(Settings *settings, SoundLibrary *library, AudioEngine *engine,
                       DecodeManager *decoder, VirtualMic *virtualMic, QWidget *parent)
    : QMainWindow(parent)
    , m_settings(settings)
    , m_library(library)
    , m_engine(engine)
    , m_decoder(decoder)
    , m_virtualMic(virtualMic)
{
    setWindowTitle(tr("Pipecast"));
    setAcceptDrops(true);
    // The height has room to spare: under the list there is now the
    // sound's volume row as well, and at 620 the list was noticeably
    // squeezed.
    resize(880, 700);

    buildUi();
    connectSignals();
    restoreState();
    registerShortcuts();
}

MainWindow::~MainWindow() = default;

// ---------------------------------------------------------------------------
// Building the interface
// ---------------------------------------------------------------------------

void MainWindow::buildUi()
{
    auto *central = new QWidget(this);
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // --- the search and button row -----------------------------------------
    auto *topBar = new QWidget(central);
    auto *topLayout = new QHBoxLayout(topBar);
    topLayout->setContentsMargins(8, 8, 8, 4);
    topLayout->setSpacing(6);

    m_search = new QLineEdit(topBar);
    m_search->setPlaceholderText(tr("Search the sounds…"));
    m_search->setClearButtonEnabled(true);
    m_search->addAction(QIcon::fromTheme(QStringLiteral("search")), QLineEdit::LeadingPosition);

    QToolButton *addButton = toolButton(QStringLiteral("list-add"),
                                        tr("Add sounds from files"), topBar);
    QToolButton *folderButton = toolButton(QStringLiteral("folder-open"),
                                           tr("Open the sounds folder"), topBar);
    m_addButton = addButton;
    m_folderButton = folderButton;

    // The switch between the program's two halves. With a caption rather
    // than a bare icon: this is not a small command but a change of mode,
    // and it has to be noticeable.
    m_modeButton = toolButton(QStringLiteral("document-share"),
                              tr("Relay"), topBar, tr("Relay"));
    m_modeButton->setText(tr("Relay"));
    m_modeButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_modeButton->setCheckable(true);
    m_modeButton->setToolTip(tr(
        "Relay mode\n\n"
        "Sends whatever is playing on the computer into the microphone, at the "
        "same volume you hear it yourself."));

    m_speechButton = toolButton(QStringLiteral("text-field"), QString(), topBar, tr("Speech"));
    m_speechButton->setCheckable(true);
    m_speechButton->setToolTip(tr(
        "Text to speech\n\n"
        "What you type is spoken into the microphone — like any other sound, at "
        "the same volumes."));

    m_editButton = toolButton(QStringLiteral("document-edit"), QString(), topBar);
    m_editButton->setCheckable(true);
    m_editButton->setToolTip(tr(
        "Editing mode\n\n"
        "Tiles can be dragged with the mouse and renamed with a double click.\n"
        "Sounds do not start meanwhile, so nothing is played by accident."));

    m_catalogButton = toolButton(QStringLiteral("internet-web-browser"),
                                 tr("Sound catalog"), topBar, tr("Catalog"));
    m_catalogButton->setToolTip(tr(
        "Sound catalog\n\n"
        "A search through the open Myinstants catalog. What you find is previewed "
        "in your headphones and added to the category you choose."));
    connect(m_catalogButton, &QToolButton::clicked, this, &MainWindow::openCatalog);

    QToolButton *settingsButton = toolButton(QStringLiteral("configure"),
                                             tr("Settings"), topBar);

    connect(addButton, &QToolButton::clicked, this, [this] {
        const QStringList files = QFileDialog::getOpenFileNames(
            this, tr("Choose sounds"), QDir::homePath(),
            tr("Audio (*.mp3 *.wav *.ogg *.opus *.flac *.m4a *.aac);;All files (*)"));
        if (!files.isEmpty()) {
            const QString category = m_category->currentCategory();
            m_library->importFiles(files,
                category == SoundLibrary::rootCategoryLabel() ? QString() : category);
        }
    });

    connect(folderButton, &QToolButton::clicked, this, [this] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_library->rootPath()));
    });
    connect(settingsButton, &QToolButton::clicked, this, &MainWindow::openSettings);

    // A spacer in the search box's place. Without it the mode and
    // settings buttons slid left when the search hides in the relay — the
    // button jumped under the cursor at every switch.
    m_topSpacer = new QWidget(topBar);
    m_topSpacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_topSpacer->hide();

    topLayout->addWidget(m_search, 1);
    topLayout->addWidget(m_topSpacer, 1);
    topLayout->addWidget(addButton);
    topLayout->addWidget(folderButton);
    topLayout->addWidget(m_catalogButton);
    topLayout->addWidget(m_editButton);
    topLayout->addWidget(m_speechButton);
    topLayout->addWidget(m_modeButton);
    topLayout->addWidget(settingsButton);
    root->addWidget(topBar);

    // --- the program's two halves ------------------------------------------
    // The soundboard and the relay are different occupations, so they do
    // not get in each other's way in one window but live on separate
    // pages.
    m_pages = new QStackedWidget(central);

    auto *padPage = new QWidget(m_pages);
    auto *padLayout = new QVBoxLayout(padPage);
    padLayout->setContentsMargins(0, 0, 0, 0);
    padLayout->setSpacing(0);

    m_category = new CategoryBar(padPage);
    padLayout->addWidget(m_category);

    m_grid = new SoundGrid(padPage);
    padLayout->addWidget(m_grid, 1);

    m_pages->addWidget(padPage);

    m_router = new BroadcastRouter(m_settings, this);
    m_broadcast = new BroadcastPage(m_router, m_pages);
    m_pages->addWidget(m_broadcast);

    root->addWidget(m_pages, 1);

    // --- the speech bar ----------------------------------------------------
    m_speech = new Speech(this);

    m_speechBar = new QWidget(central);
    auto *speechLayout = new QHBoxLayout(m_speechBar);
    speechLayout->setContentsMargins(8, 4, 8, 4);
    speechLayout->setSpacing(6);

    m_speechInput = new QLineEdit(m_speechBar);
    m_speechInput->setPlaceholderText(m_speech->isAvailable()
        ? tr("Write what to say and press Enter")
        : tr("No speech synthesis is installed"));
    m_speechInput->setEnabled(m_speech->isAvailable());
    m_speechInput->setToolTip(m_speech->upgradeHint());

    auto *stopSpeech = new QToolButton(m_speechBar);
    stopSpeech->setText(QStringLiteral("■"));
    stopSpeech->setToolTip(tr("Cut the phrase short — for when you accidentally "
                              "sent a wall of text to be spoken"));
    connect(stopSpeech, &QToolButton::clicked, this, [this] {
        m_speech->cancel();
        if (m_speechVoice != 0) {
            m_engine->stopVoice(m_speechVoice);
            m_speechVoice = 0;
        }
    });

    auto *sayButton = new QToolButton(m_speechBar);
    sayButton->setText(tr("Say"));
    sayButton->setEnabled(m_speech->isAvailable());
    connect(sayButton, &QToolButton::clicked, this, &MainWindow::speakTyped);
    connect(m_speechInput, &QLineEdit::returnPressed, this, &MainWindow::speakTyped);

    m_speech->setRate(m_settings->speechRate());

    // Choosing a voice. The characters are put together from espeak
    // variants; RHVoice's natural voices add themselves to the list if
    // they are installed.
    auto *voiceBox = new QComboBox(m_speechBar);
    for (const Speech::Voice &voice : m_speech->voices()) {
        voiceBox->addItem(voice.label, voice.id);
    }
    if (voiceBox->count() > 0) {
        const int saved = voiceBox->findData(m_settings->speechVoice());
        voiceBox->setCurrentIndex(saved >= 0 ? saved : 0);
        m_speech->setVoice(voiceBox->currentData().toString());
    }
    voiceBox->setToolTip(tr("The voice. \"Stephen Hawking\" and \"V1\" are chosen "
                            "synthesiser characters, not recordings."));
    connect(voiceBox, &QComboBox::currentIndexChanged, this, [this, voiceBox](int) {
        const QString id = voiceBox->currentData().toString();
        m_speech->setVoice(id);
        m_settings->setSpeechVoice(id);
    });

    // The rate as a list rather than a slider: in a cramped row a slider
    // is awkward to aim at, and there was no way to get the usual value
    // back — now it is simply one of the entries and is marked as such.
    auto *rateBox = new QComboBox(m_speechBar);
    struct RatePreset { const char *label; int wpm; };
    static const RatePreset ratePresets[] = {
        {QT_TR_NOOP("Very slow"),   95},
        {QT_TR_NOOP("Slow"),        115},
        {QT_TR_NOOP("Normal"),      135},
        {QT_TR_NOOP("Fast"),        165},
        {QT_TR_NOOP("Very fast"),   200},
    };
    for (const RatePreset &preset : ratePresets) {
        rateBox->addItem(tr(preset.label), preset.wpm);
    }

    // The nearest to what was saved: the value may have come from the old
    // slider, where the step was arbitrary.
    {
        const int saved = m_settings->speechRate();
        int best = 0;
        for (int i = 0; i < rateBox->count(); ++i) {
            if (std::abs(rateBox->itemData(i).toInt() - saved)
                < std::abs(rateBox->itemData(best).toInt() - saved)) {
                best = i;
            }
        }
        rateBox->setCurrentIndex(best);
        m_speech->setRate(rateBox->currentData().toInt());
    }

    rateBox->setToolTip(tr("The speech rate. \"Normal\" is the one at which "
                           "speech stays intelligible."));
    connect(rateBox, &QComboBox::currentIndexChanged, this, [this, rateBox](int) {
        const int wpm = rateBox->currentData().toInt();
        m_settings->setSpeechRate(wpm);
        m_speech->setRate(wpm);
    });

    speechLayout->addWidget(m_speechInput, 1);
    speechLayout->addWidget(voiceBox);
    speechLayout->addWidget(rateBox);
    speechLayout->addWidget(sayButton);
    speechLayout->addWidget(stopSpeech);

    // The arrows step through the history, as in a command line. The
    // handler is installed as a filter, to avoid making a subclass for the
    // sake of two keys.
    m_speechHistory = m_settings->speechHistory();
    m_speechInput->installEventFilter(this);

    // The moment a person starts typing themselves, stepping through the
    // history ends: the next "up" should give the freshest phrase rather
    // than carry on from the middle of the list. textEdited only fires on
    // manual input; substituting from the history does not raise it.
    connect(m_speechInput, &QLineEdit::textEdited, this, [this] {
        m_speechHistoryPos = -1;
        m_speechDraft.clear();
    });
    m_speechBar->hide();
    root->addWidget(m_speechBar);

    // --- the waveform ------------------------------------------------------
    // Until a sound is selected the strip hides entirely: an empty ribbon
    // with a caption took up room and looked like a hole.
    m_waveformArea = new QWidget(central);
    auto *waveLayout = new QVBoxLayout(m_waveformArea);
    waveLayout->setContentsMargins(0, 0, 0, 0);
    waveLayout->setSpacing(0);

    auto *line = new QFrame(m_waveformArea);
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);
    waveLayout->addWidget(line);

    m_waveform = new WaveformWidget(m_waveformArea);

    // The selected sound's volume lives here rather than on the wheel over
    // a tile: the wheel in a list means scrolling, and that must not be
    // taken away from a long list.
    auto *gainRow = new QWidget(m_waveformArea);
    auto *gainLayout = new QHBoxLayout(gainRow);
    gainLayout->setContentsMargins(8, 2, 8, 2);
    gainLayout->setSpacing(6);

    auto *gainCaption = new QLabel(tr("Sound volume"), gainRow);
    gainCaption->setEnabled(false);

    m_soundGain = new ClickableSlider(Qt::Horizontal, gainRow);
    m_soundGain->setRange(0, 200);
    m_soundGain->setValue(100);
    m_soundGain->setToolTip(tr("This sound's own volume. Ctrl + the wheel over a "
                               "tile does the same thing."));

    m_soundGainLabel = new QLabel(gainRow);
    m_soundGainLabel->setMinimumWidth(46);
    m_soundGainLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    auto *gainReset = new QToolButton(gainRow);
    gainReset->setText(QStringLiteral("⟲"));
    gainReset->setToolTip(tr("Return to the usual volume"));
    gainReset->setCursor(Qt::PointingHandCursor);
    connect(gainReset, &QToolButton::clicked, this, [this] { m_soundGain->setValue(100); });

    connect(m_soundGain, &QSlider::valueChanged, this, [this](int percent) {
        Sound *sound = m_library->soundAt(m_shownSound);
        if (!sound || int(sound->gain() * 100 + 0.5f) == percent) {
            return;
        }
        sound->setGain(percent / 100.0f);
        m_library->save();
        m_grid->updateGain(sound->path(), percent);
        m_soundGainLabel->setText(QStringLiteral("%1 %").arg(percent));
        applyLiveGain(m_shownSound, sound->gain());
    });

    gainLayout->addWidget(gainCaption);
    gainLayout->addWidget(m_soundGain, 1);
    gainLayout->addWidget(m_soundGainLabel);
    gainLayout->addWidget(gainReset);

    // The volume above, the waveform below — right up against the
    // playback buttons. That way it is a short reach from the seek point
    // to "stop" and "pause" rather than across the whole panel.
    waveLayout->addWidget(gainRow);
    waveLayout->addWidget(m_waveform);
    m_waveformArea->hide();
    root->addWidget(m_waveformArea);

    // --- the transport and the volumes on one row --------------------------
    auto *bottom = new QWidget(central);
    m_bottomBar = bottom;
    auto *bottomLayout = new QHBoxLayout(bottom);
    bottomLayout->setContentsMargins(8, 2, 8, 2);
    bottomLayout->setSpacing(4);

    m_playPause = toolButton(QStringLiteral("media-playback-start"),
                             tr("Play the selected sound"), bottom);
    m_playPause->setIconSize({26, 26});

    QToolButton *stopButton = toolButton(QStringLiteral("media-playback-stop"),
                                         tr("Stop everything"), bottom);
    stopButton->setIconSize({26, 26});
    connect(stopButton, &QToolButton::clicked, this, &MainWindow::stopAll);

    m_loopButton = toolButton(QStringLiteral("media-playlist-repeat"),
                              tr("Repeat the sound over and over"), bottom, tr("↻"));
    m_loopButton->setCheckable(true);
    m_loopButton->setIconSize({22, 22});

    m_volumes = new VolumePanel(bottom);

    bottomLayout->addWidget(m_playPause);
    bottomLayout->addWidget(stopButton);
    bottomLayout->addWidget(m_loopButton);
    bottomLayout->addWidget(m_volumes, 1);
    root->addWidget(bottom);

    setCentralWidget(central);

    m_nowPlaying = new QLabel(this);
    statusBar()->addWidget(m_nowPlaying, 1);
    m_micStatus = new QLabel(this);
    statusBar()->addPermanentWidget(m_micStatus);

    m_tick = new QTimer(this);
    m_tick->setInterval(kTickIntervalMs);
    // Not start(): the tick is set going when needed and stops itself
    // when there is nothing to do. It used to run round the clock — sixty
    // wake-ups a second on an idle window with nothing playing in it.
}

void MainWindow::connectSignals()
{
    connect(m_search, &QLineEdit::textChanged, this, [this] { refreshGrid(); });

    connect(m_category, &CategoryBar::categoryChanged, this, [this](const QString &category) {
        m_settings->setLastCategory(category);
        refreshGrid();
    });
    connect(m_category, &CategoryBar::addCategoryRequested,
            this, &MainWindow::createCategory);
    connect(m_category, &CategoryBar::renameRequested,
            this, &MainWindow::onCategoryRenameRequested);
    connect(m_category, &CategoryBar::moveRequested,
            this, &MainWindow::onCategoryMoveRequested);
    connect(m_category, &CategoryBar::openFolderRequested, this, [this](const QString &category) {
        QString path = m_library->rootPath();
        if (category != SoundLibrary::rootCategoryLabel()) {
            path += QLatin1Char('/') + category;
        }
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    });

    // --- the grid ----------------------------------------------------------
    connect(m_grid, &SoundGrid::selectionChanged, this, [this](const QString &path) {
        showSound(m_library->indexOfPath(path));
    });
    connect(m_grid, &SoundGrid::activated, this, [this](const QString &path) {
        if (m_editMode) {
            renameSound(path);
        } else {
            playSound(m_library->indexOfPath(path));
        }
    });
    connect(m_grid, &SoundGrid::renameRequested, this, &MainWindow::renameSound);

    connect(m_grid, &SoundGrid::imageRequested, this, [this](const QString &path) {
        Sound *sound = m_library->soundAt(m_library->indexOfPath(path));
        if (!sound) {
            return;
        }

        const QString file = QFileDialog::getOpenFileName(
            this, tr("A picture for \"%1\"").arg(sound->title()),
            sound->imagePath().isEmpty() ? QDir::homePath() : sound->imagePath(),
            tr("Pictures (*.png *.jpg *.jpeg *.webp *.gif *.bmp);;All files (*)"));

        // An empty choice means cancel rather than "remove". Removing is
        // done with the cross in the same menu, or an accidental "Cancel"
        // would wipe the picture.
        if (file.isEmpty()) {
            return;
        }

        sound->setImagePath(file);
        m_library->save();
        m_grid->updateImage(path, file);
    });

    connect(m_grid, &SoundGrid::shortcutRequested, this, [this](const QString &path) {
        Sound *sound = m_library->soundAt(m_library->indexOfPath(path));
        if (!sound) {
            return;
        }
        if (ShortcutsPage::assignToSound(m_settings, m_hotkeys, path, sound->title(), this)) {
            applyHotkeyBindings();
        }
    });

    // A preview to yourself: the other end hears nothing at that moment.
    connect(m_grid, &SoundGrid::previewRequested, this, [this](const QString &path) {
        Sound *sound = m_library->soundAt(m_library->indexOfPath(path));
        if (!sound) {
            return;
        }
        AudioDataPtr data = m_decoder->acquire(sound->path().toStdString());
        m_previewVoice = m_engine->play(data, sound->startPositionMs() * kSampleRate / 1000,
                                        m_volumes->isNuclear() ? 1.0f : sound->gain(),
                                        AudioEngine::ToMonitorOnly);
        m_previewSound = m_library->indexOfPath(path);
        ensureTicking();
        statusBar()->showMessage(tr("Previewing \"%1\" — to you only").arg(sound->title()), 3000);
    });

    connect(m_grid, &SoundGrid::gainStepRequested, this, [this](const QString &path, int step) {
        const int index = m_library->indexOfPath(path);
        Sound *sound = m_library->soundAt(index);
        if (!sound) {
            return;
        }
        // qRound rather than int: truncating the fraction caused drift —
        // 0.95f × 100 is 94.99999, and the step was counted from 94 while
        // the tile drew a rounded 95. That is where values like 99 % with
        // a step of five came from.
        const int percent = std::clamp(qRound(sound->gain() * 100.0f) + step,
                                       kMinGainPercent, kMaxGainPercent);
        sound->setGain(percent / 100.0f);
        m_library->save();
        m_grid->updateGain(path, percent);
        applyLiveGain(index, sound->gain());
        if (index == m_shownSound) {
            QSignalBlocker blocker(m_soundGain);
            m_soundGain->setValue(percent);
            m_soundGainLabel->setText(QStringLiteral("%1 %").arg(percent));
        }
        statusBar()->showMessage(tr("Volume of \"%1\": %2 %").arg(sound->title()).arg(percent), 2500);
    });
    connect(m_grid, &SoundGrid::moveToCategoryRequested, this, &MainWindow::moveSoundToCategory);
    connect(m_grid, &SoundGrid::orderChanged, this, [this](const QStringList &paths) {
        const QString category = m_category->currentCategory();
        m_library->reorderCategory(
            category == SoundLibrary::rootCategoryLabel() ? QString() : category, paths);
    });

    connect(m_editButton, &QToolButton::toggled, this, &MainWindow::setEditMode);

    connect(m_speechButton, &QToolButton::toggled, this, [this](bool on) {
        m_speechBar->setVisible(on);
        m_settings->setSpeechBarOpen(on);
        if (on) {
            m_speechInput->setFocus();
            if (!m_speech->isAvailable()) {
                statusBar()->showMessage(m_speech->upgradeHint(), 10000);
            }
        }
    });

    // A finished phrase goes the same way as an ordinary sound: the
    // decoder, the engine, the separate volumes, the red button. Nothing
    // special had to be written for speech.
    connect(m_speech, &Speech::ready, this, [this](const QString &wav) {
        // forget() must not be called here: it cuts short the decoding
        // that has only just begun, and the phrase goes off into silence.
        // The cache clears itself when the file is overwritten by the next
        // phrase — the path is the same, so the cache entry is simply
        // refreshed.
        m_decoder->forget(wav.toStdString());
        AudioDataPtr data = m_decoder->acquire(wav.toStdString());
        // The voices put out different levels: SAM is nearly 12 dB louder
        // than espeak. Without levelling, switching voices would change
        // the volume on the air, and the other end would get that out of
        // the blue.
        m_speechVoice = m_engine->play(data, 0, m_speech->currentVoiceGain());
    });
    connect(m_speech, &Speech::failed, this, [this](const QString &reason) {
        statusBar()->showMessage(reason, 8000);
    });

    connect(m_modeButton, &QToolButton::toggled, this, [this](bool broadcast) {
        // The new half fades in: an instant substitution looked like a
        // jolt rather than a move to another tool.
        QWidget *page = m_pages->widget(broadcast ? 1 : 0);
        auto *fade = new QGraphicsOpacityEffect(page);
        page->setGraphicsEffect(fade);

        auto *animation = new QPropertyAnimation(fade, "opacity", this);
        animation->setDuration(200);
        animation->setStartValue(0.0);
        animation->setEndValue(1.0);
        animation->setEasingCurve(QEasingCurve::OutCubic);
        connect(animation, &QPropertyAnimation::finished, page, [page] {
            // The effect is taken off: it repaints the widget through a
            // buffer and needlessly slows the tile animations.
            page->setGraphicsEffect(nullptr);
        });
        animation->start(QAbstractAnimation::DeleteWhenStopped);

        m_pages->setCurrentIndex(broadcast ? 1 : 0);
        // Frequent polling of the graph is only needed while someone is
    // looking at the relay.
        m_router->setWatching(broadcast);
        // The search and editing mode belong to the soundboard — they
        // have no business in the relay.
        // The mode is a separate tool rather than a tab inside the
        // soundboard. So everything to do with sounds travels away with
        // the page: the search, adding files, editing, the waveform and
        // the volume panel.
        m_search->setVisible(!broadcast);
        m_topSpacer->setVisible(broadcast);
        m_editButton->setVisible(!broadcast);
        m_addButton->setVisible(!broadcast);
        m_folderButton->setVisible(!broadcast);
        // The playback panel is usually not needed in the relay, but if a
        // soundboard sound is still playing there would be nothing to stop
        // it with.
        m_bottomBar->setVisible(!broadcast || m_currentVoice != 0);
        m_waveformArea->setVisible(!broadcast && m_shownSound >= 0);
        if (broadcast && m_editButton->isChecked()) {
            m_editButton->setChecked(false);
        }
    });

    connect(m_router, &BroadcastRouter::failed, this, [this](const QString &reason) {
        statusBar()->showMessage(reason, 8000);
    });

    connect(m_playPause, &QToolButton::clicked, this, [this] {
        if (m_currentVoice != 0) {
            togglePause();
        } else {
            playSelected();
        }
    });

    connect(m_library, &SoundLibrary::libraryChanged, this, [this] {
        updateCategoryBar();
        refreshGrid();
    });

    connect(m_waveform, &WaveformWidget::scrubbed, this, &MainWindow::onScrubbed);
    connect(m_waveform, &WaveformWidget::cueActivated, this, &MainWindow::onCueActivated);
    connect(m_waveform, &WaveformWidget::cueAddRequested, this, &MainWindow::onCueAddRequested);
    connect(m_waveform, &WaveformWidget::cueRemoveRequested, this, &MainWindow::onCueRemoveRequested);
    connect(m_waveform, &WaveformWidget::cueRenameRequested, this, &MainWindow::onCueRenameRequested);
    connect(m_waveform, &WaveformWidget::cueSetDefaultRequested,
            this, &MainWindow::onCueSetDefaultRequested);

    connect(m_volumes, &VolumePanel::micVolumeChanged, this, [this](float value) {
        m_settings->setMicVolume(value);
        applyVolumes();
    });
    connect(m_volumes, &VolumePanel::monitorVolumeChanged, this, [this](float value) {
        m_settings->setMonitorVolume(value);
        applyVolumes();
    });
    connect(m_volumes, &VolumePanel::linkedChanged, this, [this](bool linked) {
        m_settings->setVolumesLinked(linked);
    });
    connect(m_volumes, &VolumePanel::monitorEnabledChanged, this, [this](bool enabled) {
        m_settings->setMonitorEnabled(enabled);
        applyVolumes();
    });
    connect(m_volumes, &VolumePanel::nuclearChanged, this, [this](bool on) {
        m_settings->setNuclearMode(on);
        applyVolumes();
        statusBar()->showMessage(on
            ? tr("☢ The red button is armed — volume ×%1")
                  .arg(int(VolumePanel::kNuclearGain))
            : tr("The red button is off"), 5000);
    });

    connect(m_tick, &QTimer::timeout, this, &MainWindow::onTick);
    connect(m_virtualMic, &VirtualMic::statusChanged,
            this, &MainWindow::onVirtualMicStatusChanged);

    // The microphone's state depends on the audio graph, and that is
    // already being watched. It used to be asked again on a timer, running
    // pactl every two seconds — the very scheme we tore out of the relay,
    // just in another place.
    connect(m_router, &BroadcastRouter::graphChanged, this, [this] {
        m_virtualMic->check();
    });

}

void MainWindow::restoreState()
{
    m_volumes->setLinked(m_settings->volumesLinked());
    m_volumes->setMicVolume(m_settings->micVolume());
    m_volumes->setMonitorVolume(m_settings->monitorVolume());
    m_volumes->setMonitorEnabled(m_settings->monitorEnabled());

    // The nuclear mode is deliberately not restored: people forget it is
    // on.
    m_volumes->setNuclear(false);
    applyVolumes();

    m_grid->setStyle(m_settings->tileStyle() == QLatin1String("squares")
                         ? SoundGrid::Style::Squares
                         : SoundGrid::Style::Rows);

    m_library->setCategoryOrder(m_settings->categoryOrder());

    if (m_settings->hasLastCategory()) {
        m_category->setCurrentCategory(m_settings->lastCategory());
    }

    updateCategoryBar();
    refreshGrid();
    setEditMode(false);

    // The speech bar opens straight away if that is how it was left.
    if (m_settings->speechBarOpen()) {
        m_speechButton->setChecked(true);
    }

    onVirtualMicStatusChanged();

    // --- the keys that save movements --------------------------------------
    auto *playShortcut = new QShortcut(QKeySequence(Qt::Key_Space), this);
    connect(playShortcut, &QShortcut::activated, this, [this] {
        if (m_currentVoice != 0) {
            togglePause();
        } else {
            playSelected();
        }
    });

    auto *stopShortcut = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    connect(stopShortcut, &QShortcut::activated, this, &MainWindow::stopAll);

    auto *renameShortcut = new QShortcut(QKeySequence(Qt::Key_F2), this);
    connect(renameShortcut, &QShortcut::activated, this, [this] {
        if (!m_grid->selectedPath().isEmpty()) {
            renameSound(m_grid->selectedPath());
        }
    });

    auto *findShortcut = new QShortcut(QKeySequence::Find, this);
    connect(findShortcut, &QShortcut::activated, this, [this] {
        m_search->setFocus();
        m_search->selectAll();
    });

    const QByteArray geometry = m_settings->windowGeometry();
    if (!geometry.isEmpty()) {
        restoreGeometry(geometry);
    }
}

void MainWindow::registerShortcuts()
{
    // The only mechanism for global keys is our own service. The xdg
    // portal was removed from here: it TAKES the key, which makes typing
    // with it impossible, individual sounds cannot be bound through it,
    // and on top of that the application depended on what had been set up
    // in KDE.
    m_hotkeys = new HotkeyClient(this);
    connect(m_hotkeys, &HotkeyClient::activated, this, &MainWindow::onShortcutActivated);
    connect(m_hotkeys, &HotkeyClient::connected, this, &MainWindow::applyHotkeyBindings);
    m_hotkeys->start();
}

QString MainWindow::shortcutLabelFor(const QString &soundPath) const
{
    const QString combo =
        m_settings->hotkeyBindings().value(QString::fromLatin1(kSoundActionPrefix) + soundPath);

    int code = 0;
    int mods = 0;
    if (combo.isEmpty() || !parseCombo(combo, &code, &mods)) {
        return {};
    }
    return comboName(code, mods);
}

void MainWindow::applyHotkeyBindings()
{
    if (m_hotkeys) {
        m_hotkeys->setNumpadNeedsNumLock(m_settings->numpadNeedsNumLock());
        m_hotkeys->setBindings(m_settings->hotkeyBindings());
    }

    // Sounds with keys are warmed up in advance.
    //
    // They are fired without being selected in the list, so the ordinary
    // warm-up on selection never reaches them — and the first press waited
    // for the file to be read from disk. Measured: a cold file gives its
    // first sound after 35 ms, a warm one instantly.
    const QString prefix = QString::fromLatin1(kSoundActionPrefix);
    const QHash<QString, QString> bindings = m_settings->hotkeyBindings();
    for (auto it = bindings.constBegin(); it != bindings.constEnd(); ++it) {
        if (!it.key().startsWith(prefix)) {
            continue;
        }
        const QString path = it.key().mid(prefix.size());
        if (m_library->indexOfPath(path) >= 0) {
            m_decoder->preload(path.toStdString());
        }
        m_grid->updateShortcut(path, shortcutLabelFor(path));
    }
}

void MainWindow::remapSoundBinding(const QString &oldPath, const QString &newPath)
{
    const QString prefix = QString::fromLatin1(kSoundActionPrefix);

    QHash<QString, QString> bindings = m_settings->hotkeyBindings();
    const QString combo = bindings.take(prefix + oldPath);
    if (combo.isEmpty()) {
        return;
    }

    // A key is bound to a path, and renaming a sound renames the file.
    // Without moving it, the binding would be left hanging on a path that
    // does not exist and would silently stop working.
    bindings.insert(prefix + newPath, combo);
    m_settings->setHotkeyBindings(bindings);
    applyHotkeyBindings();
}

// ---------------------------------------------------------------------------
// Contents
// ---------------------------------------------------------------------------

void MainWindow::refreshGrid()
{
    const QString category = m_category->currentCategory();
    const QString search = m_search->text();

    QList<GridItem> items;
    for (const Sound &sound : m_library->sounds()) {
        const QString soundCategory = sound.category().isEmpty()
            ? SoundLibrary::rootCategoryLabel()
            : sound.category();

        if (!category.isEmpty() && soundCategory != category) {
            continue;
        }
        if (!search.isEmpty() && !sound.title().contains(search, Qt::CaseInsensitive)) {
            continue;
        }

        items.append(GridItem{sound.path(), sound.title(),
                              formatDuration(sound.durationMs()), sound.defaultCue() >= 0,
                              qRound(sound.gain() * 100.0f),
                              shortcutLabelFor(sound.path()),
                              sound.imagePath()});
    }

    m_grid->setItems(items);
}

void MainWindow::updateCategoryBar()
{
    QHash<QString, int> counts;
    for (const Sound &sound : m_library->sounds()) {
        counts[sound.category().isEmpty() ? SoundLibrary::rootCategoryLabel()
                                          : sound.category()] += 1;
    }

    m_category->setCategories(SoundLibrary::rootCategoryLabel(),
                              m_library->categories(), counts, tr("All"));
}

void MainWindow::showSound(int soundIndex)
{
    Sound *sound = m_library->soundAt(soundIndex);

    m_shownSound = soundIndex;
    m_waveformFinal = false;
    m_waveform->setSound(sound);
    m_waveformArea->setVisible(sound != nullptr);

    if (!sound) {
        m_shownData.reset();
        m_waveform->setAudioData(nullptr);
        return;
    }

    // The slider shows the volume of the selected sound in particular.
    {
        const int percent = int(sound->gain() * 100 + 0.5f);
        QSignalBlocker blocker(m_soundGain);
        m_soundGain->setValue(percent);
        m_soundGainLabel->setText(QStringLiteral("%1 %").arg(percent));
    }

    // Warmed up in advance: by the time it is pressed the sound is
    // already in memory.
    m_shownData = m_decoder->acquire(sound->path().toStdString());
    m_waveform->setAudioData(m_shownData);
    ensureTicking();
}

int MainWindow::currentSoundIndex() const
{
    return m_library->indexOfPath(m_grid->selectedPath());
}

// ---------------------------------------------------------------------------
// Playback
// ---------------------------------------------------------------------------

void MainWindow::playSound(int soundIndex, qint64 positionMs)
{
    Sound *sound = m_library->soundAt(soundIndex);
    if (!sound) {
        return;
    }

    if (m_settings->singleSoundMode() || m_currentSound == soundIndex) {
        m_engine->stopAll();
    }

    AudioDataPtr data = m_decoder->acquire(sound->path().toStdString());

    const qint64 startMs = (positionMs >= 0) ? positionMs : sound->startPositionMs();

    // In the nuclear mode a sound's own volume is not applied: it brings
    // quiet recordings up to the level of the rest, whereas the job here
    // is the exact opposite — to put everything out at one extreme
    // level.
    const float gain = m_volumes->isNuclear() ? 1.0f : sound->gain();
    m_currentVoice = m_engine->play(data, startMs * kSampleRate / 1000, gain);
    m_currentSound = soundIndex;
    m_paused = false;
    m_voiceStarted = false;
    m_voiceStartedAt = QDateTime::currentMSecsSinceEpoch();

    m_playPause->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-pause")));
    m_grid->setPlayingPath(sound->path());
    ensureTicking();

    if (m_shownSound != soundIndex) {
        showSound(soundIndex);
    }
}

void MainWindow::applyLiveGain(int soundIndex, float gain)
{
    if (soundIndex < 0) {
        return;
    }

    // In the nuclear mode a sound's own volume is out of play — there
    // everything sounds at one extreme level, and what is playing must not
    // be touched.
    if (m_volumes->isNuclear()) {
        return;
    }

    if (m_previewSound == soundIndex && m_previewVoice != 0) {
        m_engine->setVoiceGain(m_previewVoice, gain);
    }
    if (m_currentSound == soundIndex && m_currentVoice != 0) {
        m_engine->setVoiceGain(m_currentVoice, gain);
    }
}

void MainWindow::playSelected()
{
    const int index = currentSoundIndex();
    if (index >= 0) {
        playSound(index);
    }
}

void MainWindow::stopAll()
{
    m_engine->stopAll();
    m_currentVoice = 0;
    m_currentSound = -1;
    m_previewVoice = 0;
    m_previewSound = -1;
    m_paused = false;

    m_playPause->setIcon(QIcon::fromTheme(QStringLiteral("media-playback-start")));
    m_waveform->setPlayPosition(-1);
    m_nowPlaying->clear();
    m_grid->setPlayingPath(QString());
}

void MainWindow::togglePause()
{
    if (m_currentVoice == 0) {
        return;
    }
    m_paused = !m_paused;
    m_engine->setPausedAll(m_paused);
    m_playPause->setIcon(QIcon::fromTheme(m_paused
        ? QStringLiteral("media-playback-start")
        : QStringLiteral("media-playback-pause")));
}

void MainWindow::onScrubbed(qint64 positionMs, bool finished)
{
    const int shown = m_shownSound;
    if (shown < 0) {
        return;
    }

    if (m_currentVoice != 0 && m_currentSound == shown) {
        // What is playing is sought continuously, right through the drag.
        m_engine->seek(m_currentVoice, positionMs * kSampleRate / 1000);
        if (m_paused) {
            togglePause();
        }
        return;
    }

    // What is stopped is started once, on release.
    if (finished) {
        playSound(shown, positionMs);
    }
}

// ---------------------------------------------------------------------------
// Editing
// ---------------------------------------------------------------------------

void MainWindow::setEditMode(bool on)
{
    m_editMode = on;
    m_grid->setEditMode(on);

    if (on) {
        stopAll();
        statusBar()->showMessage(
            tr("Editing mode: drag the tiles with the mouse, double-click to "
               "rename, right-click for the menu"), 8000);
    } else {
        statusBar()->clearMessage();
    }
}

void MainWindow::speakTyped()
{
    const QString text = m_speechInput->text().trimmed();
    if (text.isEmpty()) {
        return;
    }

    // A history as in a command line: the freshest on top, and repeats do
    // not breed.
    m_speechHistory.removeAll(text);
    m_speechHistory.prepend(text);
    while (m_speechHistory.size() > 10) {
        m_speechHistory.removeLast();
    }
    m_settings->setSpeechHistory(m_speechHistory);

    // We stand ON the freshest entry rather than below it. The phrase
    // just spoken stays in the field and is also first in the history —
    // with a position of −1 the first press of up substituted exactly the
    // same text, and it looked as though the arrow did not work the first
    // time.
    m_speechHistoryPos = 0;
    m_speechDraft.clear();

    m_speech->say(text);
    m_speechInput->selectAll(); // repeat or rewrite in one movement
}

void MainWindow::renameSound(const QString &path)
{
    const int index = m_library->indexOfPath(path);
    Sound *sound = m_library->soundAt(index);
    if (!sound) {
        return;
    }

    bool ok = false;
    const QString name = QInputDialog::getText(
        this, tr("Rename the sound"),
        tr("The new name (the file on disk is renamed too):"),
        QLineEdit::Normal, sound->title(), &ok);

    if (!ok || name.trimmed().isEmpty()) {
        return;
    }

    QString error;
    QString newPath;
    if (!m_library->renameSound(index, name, &error, &newPath)) {
        QMessageBox::warning(this, tr("It was not renamed"), error);
        return;
    }

    // The path is asked of the library rather than of sound:
    // renameSound() does a rescan() inside, and the previous object has
    // been destroyed by that point.
    if (!newPath.isEmpty() && newPath != path) {
        remapSoundBinding(path, newPath);
    }
}

void MainWindow::moveSoundToCategory(const QString &path)
{
    QStringList options = m_library->categories();
    options.removeAll(m_category->currentCategory());
    if (!options.contains(SoundLibrary::rootCategoryLabel())) {
        options.prepend(SoundLibrary::rootCategoryLabel());
    }
    if (options.isEmpty()) {
        QMessageBox::information(this, tr("Nowhere to move it"),
            tr("There are no other folders yet. Create a subfolder in the sounds folder."));
        return;
    }

    bool ok = false;
    const QString target = QInputDialog::getItem(
        this, tr("Move the sound"), tr("Into which category:"), options, 0, false, &ok);
    if (!ok || target.isEmpty()) {
        return;
    }

    const int index = m_library->indexOfPath(path);
    const QString category =
        (target == SoundLibrary::rootCategoryLabel()) ? QString() : target;

    if (!m_library->moveToCategory(index, category)) {
        QMessageBox::warning(this, tr("It did not work"),
            tr("A file with that name is already in \"%1\".").arg(target));
    }
}

void MainWindow::createCategory()
{
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, tr("New category"),
        tr("The name (a subfolder will appear in the sounds folder):"),
        QLineEdit::Normal, QString(), &ok);

    const QString trimmed = name.trimmed();
    if (!ok || trimmed.isEmpty()) {
        return;
    }
    if (trimmed.contains(QLatin1Char('/'))) {
        QMessageBox::warning(this, tr("It did not work"),
                             tr("A folder name cannot contain a slash."));
        return;
    }

    const QString path = m_library->rootPath() + QLatin1Char('/') + trimmed;
    if (QFileInfo::exists(path)) {
        QMessageBox::warning(this, tr("It did not work"),
                             tr("The folder \"%1\" already exists.").arg(trimmed));
        return;
    }
    if (!QDir().mkpath(path)) {
        QMessageBox::warning(this, tr("It did not work"),
                             tr("The folder could not be created on disk."));
        return;
    }

    m_library->rescan();
    m_category->setCurrentCategory(trimmed);
    refreshGrid();
    statusBar()->showMessage(tr("The category \"%1\" has been created.").arg(trimmed), 5000);
}

void MainWindow::onCategoryRenameRequested(const QString &category)
{
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, tr("Rename the category"),
        tr("The new name (the folder on disk is renamed too):"),
        QLineEdit::Normal, category, &ok);

    if (!ok || name.trimmed().isEmpty()) {
        return;
    }

    QString error;
    if (m_library->renameCategory(category, name, &error)) {
        if (m_category->currentCategory() == category) {
            m_category->setCurrentCategory(name.trimmed());
            m_settings->setLastCategory(name.trimmed());
        }
        m_settings->setCategoryOrder(m_library->categoryOrder());
    } else if (!error.isEmpty()) {
        QMessageBox::warning(this, tr("It was not renamed"), error);
    }
}

void MainWindow::onCategoryMoveRequested(const QString &category, int delta)
{
    QStringList order = m_library->categories();
    order.removeAll(SoundLibrary::rootCategoryLabel());

    const int from = order.indexOf(category);
    if (from < 0) {
        return;
    }
    const int to = std::clamp(from + delta, 0, static_cast<int>(order.size()) - 1);
    if (to == from) {
        return;
    }

    order.move(from, to);
    m_library->setCategoryOrder(order);
    m_settings->setCategoryOrder(order);
}

// ---------------------------------------------------------------------------
// Cue points
// ---------------------------------------------------------------------------

void MainWindow::onCueActivated(int cueIndex)
{
    const Sound *sound = m_library->soundAt(m_shownSound);
    if (!sound || cueIndex < 0 || cueIndex >= sound->cuePoints().size()) {
        return;
    }
    playSound(m_shownSound, sound->cuePoints().at(cueIndex).positionMs);
}

void MainWindow::onCueAddRequested(qint64 positionMs)
{
    Sound *sound = m_library->soundAt(m_shownSound);
    if (!sound) {
        return;
    }

    bool ok = false;
    const QString name = QInputDialog::getText(
        this, tr("Cue point"), tr("What shall we call this spot?"), QLineEdit::Normal,
        tr("Point %1").arg(sound->cuePoints().size() + 1), &ok);
    if (!ok || name.trimmed().isEmpty()) {
        return;
    }

    CuePoint cue;
    cue.name = name.trimmed();
    cue.positionMs = positionMs;
    sound->addCuePoint(cue);
    refreshCurrentSound();
}

void MainWindow::onCueRemoveRequested(int cueIndex)
{
    if (Sound *sound = m_library->soundAt(m_shownSound)) {
        sound->removeCuePoint(cueIndex);
        refreshCurrentSound();
    }
}

void MainWindow::onCueRenameRequested(int cueIndex)
{
    Sound *sound = m_library->soundAt(m_shownSound);
    if (!sound || cueIndex < 0 || cueIndex >= sound->cuePoints().size()) {
        return;
    }

    bool ok = false;
    const QString name = QInputDialog::getText(
        this, tr("Cue point"), tr("The new name:"), QLineEdit::Normal,
        sound->cuePoints().at(cueIndex).name, &ok);
    if (ok && !name.trimmed().isEmpty()) {
        sound->renameCuePoint(cueIndex, name.trimmed());
        refreshCurrentSound();
    }
}

void MainWindow::onCueSetDefaultRequested(int cueIndex)
{
    if (Sound *sound = m_library->soundAt(m_shownSound)) {
        sound->setDefaultCue(cueIndex);
        refreshCurrentSound();
    }
}

void MainWindow::refreshCurrentSound()
{
    m_library->save();
    refreshGrid();
    m_waveform->update();
}

// ---------------------------------------------------------------------------
// Periodic work
// ---------------------------------------------------------------------------

void MainWindow::onTick()
{
    m_engine->collectGarbage();

    // The sound control panel appears and disappears along with playback
    // while we are in the relay.
    if (m_modeButton->isChecked()) {
        const bool needed = m_currentVoice != 0;
        if (m_bottomBar->isVisible() != needed) {
            m_bottomBar->setVisible(needed);
        }
    }

    if (m_currentVoice != 0) {
        const qint64 pos = m_engine->position(m_currentVoice);

        if (pos >= 0) {
            m_voiceStarted = true;
        } else if (!m_voiceStarted) {
            // The voice has not been picked up by the realtime thread
            // yet. This is not "it finished" but "it has not begun":
            // between the command and the engine's first quantum there
            // simply is no position.
            //
            // We wait no longer than a second: if the voice has still not
            // appeared by then, it really did fail to start.
            if (QDateTime::currentMSecsSinceEpoch() - m_voiceStartedAt < 1000) {
                return;
            }
        }

        if (pos < 0) {
            const int finished = m_currentSound;
            stopAll();
            // The repeat is started after stopAll: that resets the state,
            // and a start before it would be lost.
            if (m_loopButton->isChecked() && finished >= 0) {
                playSound(finished);
            }
        } else {
            if (m_currentSound == m_shownSound) {
                m_waveform->setPlayPosition(pos);
            }
            if (const Sound *playing = m_library->soundAt(m_currentSound)) {
                m_nowPlaying->setText(QStringLiteral("%1 — %2")
                    .arg(playing->title(), formatDuration(pos * 1000 / kSampleRate)));
            }
        }
    }

    Sound *sound = m_library->soundAt(m_shownSound);
    if (sound && m_shownData && m_shownData->isComplete()
        && sound->durationMs() != m_shownData->durationMs()) {
        // Compared with the current one rather than with zero: the file
        // may have been replaced by another under the same name, and the
        // tile would then keep the previous recording's time.
        sound->setDurationMs(m_shownData->durationMs());
        // One at a time, without a rebuild: that moved tiles under the
        // cursor and ate every fourth click.
        m_grid->updateDuration(sound->path(), formatDuration(sound->durationMs()));

        if (sound->clampToDuration(sound->durationMs())) {
            m_library->save();
            m_waveform->setSound(sound);
        }
    }

    if (m_shownData) {
        if (!m_shownData->isComplete()) {
            m_waveform->update();
        } else if (!m_waveformFinal) {
            // One mandatory frame after completion: without it the screen
            // kept the second-to-last, truncated wave for ever.
            m_waveformFinal = true;
            m_waveform->update();
        }
    }

    // Is there anything left worth waking up for?
    const bool waveformGrowing = m_shownData && !m_shownData->isComplete();
    const bool anythingLive = m_currentVoice != 0 || m_previewVoice != 0
                           || m_speechVoice != 0 || m_engine->isPlaying();

    if (!waveformGrowing && !anythingLive) {
        // One last collection of the rubbish, and off to sleep. Voices
        // that have finished are freed here, on the interface thread: it
        // must not be done on the realtime thread.
        m_engine->collectGarbage();
        m_tick->stop();
    }
}

void MainWindow::ensureTicking()
{
    if (!m_tick->isActive()) {
        m_tick->start();
    }
}

bool MainWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_speechInput || event->type() != QEvent::KeyPress) {
        return QMainWindow::eventFilter(watched, event);
    }

    auto *key = static_cast<QKeyEvent *>(event);
    const bool up = key->key() == Qt::Key_Up;
    const bool down = key->key() == Qt::Key_Down;

    if ((!up && !down) || m_speechHistory.isEmpty()) {
        return QMainWindow::eventFilter(watched, event);
    }

    if (up) {
        // On the first step up we stash the draft, so there is something
        // to come back to.
        if (m_speechHistoryPos < 0) {
            m_speechDraft = m_speechInput->text();
        }
        if (m_speechHistoryPos + 1 < m_speechHistory.size()) {
            ++m_speechHistoryPos;
        }
    } else {
        if (m_speechHistoryPos < 0) {
            return true; // there is nothing below the draft
        }
        --m_speechHistoryPos;
    }

    m_speechInput->setText(m_speechHistoryPos < 0
                           ? m_speechDraft
                           : m_speechHistory.at(m_speechHistoryPos));
    // The cursor goes to the end rather than selecting: usually a phrase
    // is added to rather than replaced outright — otherwise the very first
    // letter would wipe it.
    m_speechInput->end(false);
    return true;
}

void MainWindow::onShortcutActivated(const QString &id)
{
    const QString soundPrefix = QString::fromLatin1(kSoundActionPrefix);
    if (id.startsWith(soundPrefix)) {
        const int index = m_library->indexOfPath(id.mid(soundPrefix.size()));
        if (index >= 0) {
            playSound(index);
        }
        // The sound may have been deleted while the key stayed. We keep
        // quiet: complaining with a popup in the middle of a game is the
        // worst thing that could be done here.
        return;
    }

    if (id == QLatin1String(kShortcutStopAll)) {
        stopAll();
    } else if (id == QLatin1String(kShortcutPause)) {
        togglePause();
    } else if (id == QLatin1String(kShortcutPlayFirst)) {
        playSelected();
    }
}

void MainWindow::onVirtualMicStatusChanged()
{
    const VirtualMic::Status status = m_virtualMic->lastStatus();

    m_engine->setMicOutputEnabled(status == VirtualMic::Status::Ready
                               || status == VirtualMic::Status::NoPassthrough);

    QString icon;
    switch (status) {
    case VirtualMic::Status::Ready:         icon = QStringLiteral("✔"); break;
    case VirtualMic::Status::NoPassthrough: icon = QStringLiteral("⚠"); break;
    default:                                icon = QStringLiteral("✖"); break;
    }

    m_micStatus->setText(QStringLiteral("%1 %2").arg(icon, VirtualMic::describe(status)));
    m_micStatus->setToolTip(status == VirtualMic::Status::Ready
        ? tr("The \"Pipecast Microphone\" device is in place. Choose it in Discord or in a game.")
        : tr("Settings → Microphone → \"Repair the virtual microphone\"."));
}

void MainWindow::applyVolumes()
{
    const float boost = m_volumes->isNuclear() ? VolumePanel::kNuclearGain : 1.0f;
    m_engine->setVolume(Output::Mic, m_volumes->micVolume() * boost);
    m_engine->setVolume(Output::Monitor,
                        m_volumes->isMonitorEnabled() ? m_volumes->monitorVolume() * boost : 0.0f);
}

void MainWindow::openCatalog()
{
    // One window for the whole application: a second one just like it
    // would only confuse, and there is no point downloading one sound
    // twice.
    if (!m_catalog) {
        m_catalog = new CatalogWindow(m_settings, m_library, m_engine, m_decoder, this);
    }
    m_catalog->show();
    m_catalog->raise();
    m_catalog->activateWindow();
}

void MainWindow::openSettings()
{
    SettingsDialog dialog(m_settings, m_virtualMic, m_decoder, m_hotkeys, this);

    connect(&dialog, &SettingsDialog::soundFolderChanged, this, [this](const QString &path) {
        m_library->setRootPath(path);
    });
    connect(&dialog, &SettingsDialog::virtualMicChanged, this, [this] {
        m_virtualMic->check();
        onVirtualMicStatusChanged();
    });
    connect(&dialog, &SettingsDialog::hotkeyBindingsChanged,
            this, &MainWindow::applyHotkeyBindings);
    connect(&dialog, &SettingsDialog::tileStyleChanged, this, [this](const QString &style) {
        m_grid->setStyle(style == QLatin1String("squares") ? SoundGrid::Style::Squares
                                                          : SoundGrid::Style::Rows);
    });
    connect(&dialog, &SettingsDialog::appearanceChanged, this, [this] {
        // Tiles and cards draw themselves and know nothing about the
        // style sheet — they need an explicit nudge.
        m_category->applyStyle();
        update();
        m_grid->viewport()->update();
    });

    dialog.exec();

    m_volumes->setMonitorEnabled(m_settings->monitorEnabled());
    applyVolumes();
}

// ---------------------------------------------------------------------------
// The window
// ---------------------------------------------------------------------------

void MainWindow::closeEvent(QCloseEvent *event)
{
    m_library->save();
    m_settings->setWindowGeometry(saveGeometry());
    QMainWindow::closeEvent(event);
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
    if (files.isEmpty()) {
        return;
    }

    const QString current = m_category->currentCategory();
    const QStringList imported = m_library->importFiles(files,
        current == SoundLibrary::rootCategoryLabel() ? QString() : current);

    statusBar()->showMessage(imported.isEmpty()
        ? tr("Not a single file could be added")
        : tr("Sounds added: %1").arg(imported.size()), 5000);

    event->acceptProposedAction();
}

} // namespace sp
