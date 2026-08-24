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

/// Как часто двигаем курсор по вейвформе. 60 мс — глазу уже плавно,
/// а процессор при этом спит.
constexpr int kTickIntervalMs = 60;

/// Пределы персональной громкости звука.
constexpr int kMinGainPercent = 7;
constexpr int kMaxGainPercent = 200;

QToolButton *toolButton(const QString &icon, const QString &tip, QWidget *parent,
                        const QString &fallbackText = {})
{
    auto *button = new QToolButton(parent);
    button->setToolTip(tip);
    button->setAutoRaise(true);
    button->setIconSize({20, 20});

    // Если иконки в теме нет, кнопка без текста превращается в пустой
    // прямоугольник — её просто не видно. Так уже случилось с «cast»,
    // которой в Breeze не существует. Поэтому подпись обязательна как
    // запасной вариант.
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
    // Высота с запасом: под списком теперь ещё и строка громкости звука,
    // и при 620 список заметно ужимался.
    resize(880, 700);

    buildUi();
    connectSignals();
    restoreState();
    registerShortcuts();
}

MainWindow::~MainWindow() = default;

// ---------------------------------------------------------------------------
// Сборка интерфейса
// ---------------------------------------------------------------------------

void MainWindow::buildUi()
{
    auto *central = new QWidget(this);
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // --- строка поиска и кнопок -------------------------------------------
    auto *topBar = new QWidget(central);
    auto *topLayout = new QHBoxLayout(topBar);
    topLayout->setContentsMargins(8, 8, 8, 4);
    topLayout->setSpacing(6);

    m_search = new QLineEdit(topBar);
    m_search->setPlaceholderText(tr("Поиск по звукам…"));
    m_search->setClearButtonEnabled(true);
    m_search->addAction(QIcon::fromTheme(QStringLiteral("search")), QLineEdit::LeadingPosition);

    QToolButton *addButton = toolButton(QStringLiteral("list-add"),
                                        tr("Добавить звуки из файлов"), topBar);
    QToolButton *folderButton = toolButton(QStringLiteral("folder-open"),
                                           tr("Открыть папку со звуками"), topBar);
    m_addButton = addButton;
    m_folderButton = folderButton;

    // Переключатель половин программы. С подписью, а не голой иконкой:
    // это не мелкая команда, а смена режима, и она должна быть заметна.
    m_modeButton = toolButton(QStringLiteral("document-share"),
                              tr("Ретранслятор"), topBar, tr("Ретранслятор"));
    m_modeButton->setText(tr("Ретранслятор"));
    m_modeButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_modeButton->setCheckable(true);
    m_modeButton->setToolTip(tr(
        "Режим ретранслятора\n\n"
        "Отправляет в микрофон звук того, что играет на компьютере, "
        "с той же громкостью, с какой ты слышишь его сам."));

    m_speechButton = toolButton(QStringLiteral("text-field"), QString(), topBar, tr("Речь"));
    m_speechButton->setCheckable(true);
    m_speechButton->setToolTip(tr(
        "Текст в речь\n\n"
        "Напечатанное произносится в микрофон — как обычный звук, "
        "с теми же громкостями."));

    m_editButton = toolButton(QStringLiteral("document-edit"), QString(), topBar);
    m_editButton->setCheckable(true);
    m_editButton->setToolTip(tr(
        "Режим редактирования\n\n"
        "Плитки можно перетаскивать мышью и переименовывать двойным щелчком.\n"
        "Звуки при этом не запускаются, чтобы не сыграть случайно."));

    m_catalogButton = toolButton(QStringLiteral("internet-web-browser"),
                                 tr("Каталог звуков"), topBar, tr("Каталог"));
    m_catalogButton->setToolTip(tr(
        "Каталог звуков\n\n"
        "Поиск по открытому каталогу Myinstants. Найденное слушается "
        "в наушники и добавляется в выбранную тобой категорию."));
    connect(m_catalogButton, &QToolButton::clicked, this, &MainWindow::openCatalog);

    QToolButton *settingsButton = toolButton(QStringLiteral("configure"),
                                             tr("Настройки"), topBar);

    connect(addButton, &QToolButton::clicked, this, [this] {
        const QStringList files = QFileDialog::getOpenFileNames(
            this, tr("Выбери звуки"), QDir::homePath(),
            tr("Аудио (*.mp3 *.wav *.ogg *.opus *.flac *.m4a *.aac);;Все файлы (*)"));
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

    // Распорка на месте поиска. Без неё кнопки режима и настроек
    // съезжали влево, когда поиск прячется в ретрансляторе, — кнопка
    // прыгала под курсором при каждом переключении.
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

    // --- две половины программы --------------------------------------------
    // Саундпад и ретранслятор — разные занятия, поэтому они не мешаются
    // в одном окне, а живут на отдельных страницах.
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

    // --- строка синтеза речи -----------------------------------------------
    m_speech = new Speech(this);

    m_speechBar = new QWidget(central);
    auto *speechLayout = new QHBoxLayout(m_speechBar);
    speechLayout->setContentsMargins(8, 4, 8, 4);
    speechLayout->setSpacing(6);

    m_speechInput = new QLineEdit(m_speechBar);
    m_speechInput->setPlaceholderText(m_speech->isAvailable()
        ? tr("Напиши, что сказать, и нажми Enter")
        : tr("Синтез речи не установлен"));
    m_speechInput->setEnabled(m_speech->isAvailable());
    m_speechInput->setToolTip(m_speech->upgradeHint());

    auto *stopSpeech = new QToolButton(m_speechBar);
    stopSpeech->setText(QStringLiteral("■"));
    stopSpeech->setToolTip(tr("Прервать фразу — если случайно отправил "
                              "на синтез простыню текста"));
    connect(stopSpeech, &QToolButton::clicked, this, [this] {
        m_speech->cancel();
        if (m_speechVoice != 0) {
            m_engine->stopVoice(m_speechVoice);
            m_speechVoice = 0;
        }
    });

    auto *sayButton = new QToolButton(m_speechBar);
    sayButton->setText(tr("Сказать"));
    sayButton->setEnabled(m_speech->isAvailable());
    connect(sayButton, &QToolButton::clicked, this, &MainWindow::speakTyped);
    connect(m_speechInput, &QLineEdit::returnPressed, this, &MainWindow::speakTyped);

    m_speech->setRate(m_settings->speechRate());

    // Выбор голоса. Характеры собраны из вариантов espeak, живые голоса
    // RHVoice добавляются в список сами, если установлены.
    auto *voiceBox = new QComboBox(m_speechBar);
    for (const Speech::Voice &voice : m_speech->voices()) {
        voiceBox->addItem(voice.label, voice.id);
    }
    if (voiceBox->count() > 0) {
        const int saved = voiceBox->findData(m_settings->speechVoice());
        voiceBox->setCurrentIndex(saved >= 0 ? saved : 0);
        m_speech->setVoice(voiceBox->currentData().toString());
    }
    voiceBox->setToolTip(tr("Голос. «Стивен Хокинг» и «V1» — подобранные "
                            "характеры синтезатора, а не записи."));
    connect(voiceBox, &QComboBox::currentIndexChanged, this, [this, voiceBox](int) {
        const QString id = voiceBox->currentData().toString();
        m_speech->setVoice(id);
        m_settings->setSpeechVoice(id);
    });

    // Скорость списком, а не ползунком: в тесной строке в него неудобно
    // целиться, а вернуть обычное значение было нечем — теперь оно просто
    // один из пунктов и помечено явно.
    auto *rateBox = new QComboBox(m_speechBar);
    struct RatePreset { const char *label; int wpm; };
    static const RatePreset ratePresets[] = {
        {QT_TR_NOOP("Очень медленно"), 95},
        {QT_TR_NOOP("Медленно"),       115},
        {QT_TR_NOOP("Обычно"),         135},
        {QT_TR_NOOP("Быстро"),         165},
        {QT_TR_NOOP("Очень быстро"),   200},
    };
    for (const RatePreset &preset : ratePresets) {
        rateBox->addItem(tr(preset.label), preset.wpm);
    }

    // Ближайший к сохранённому: значение могло прийти со старого ползунка,
    // где шаг был произвольным.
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

    rateBox->setToolTip(tr("Скорость речи. «Обычно» — то, при котором "
                           "русский остаётся разборчивым."));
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

    // Стрелки листают историю, как в командной строке. Обработчик
    // ставим фильтром, чтобы не заводить наследника ради двух клавиш.
    m_speechHistory = m_settings->speechHistory();
    m_speechInput->installEventFilter(this);

    // Как только человек начал печатать сам, листание истории кончается:
    // следующее «вверх» должно дать самую свежую фразу, а не продолжить
    // с середины списка. textEdited срабатывает только на ручной ввод,
    // подстановка из истории его не поднимает.
    connect(m_speechInput, &QLineEdit::textEdited, this, [this] {
        m_speechHistoryPos = -1;
        m_speechDraft.clear();
    });
    m_speechBar->hide();
    root->addWidget(m_speechBar);

    // --- вейвформа ---------------------------------------------------------
    // Пока звук не выбран, полоса прячется целиком: пустая лента с
    // надписью занимала место и выглядела как дыра.
    m_waveformArea = new QWidget(central);
    auto *waveLayout = new QVBoxLayout(m_waveformArea);
    waveLayout->setContentsMargins(0, 0, 0, 0);
    waveLayout->setSpacing(0);

    auto *line = new QFrame(m_waveformArea);
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);
    waveLayout->addWidget(line);

    m_waveform = new WaveformWidget(m_waveformArea);

    // Громкость выбранного звука живёт здесь, а не на колесе над плиткой:
    // колесо в списке — это прокрутка, и отбирать её у длинного списка
    // нельзя.
    auto *gainRow = new QWidget(m_waveformArea);
    auto *gainLayout = new QHBoxLayout(gainRow);
    gainLayout->setContentsMargins(8, 2, 8, 2);
    gainLayout->setSpacing(6);

    auto *gainCaption = new QLabel(tr("Громкость звука"), gainRow);
    gainCaption->setEnabled(false);

    m_soundGain = new ClickableSlider(Qt::Horizontal, gainRow);
    m_soundGain->setRange(0, 200);
    m_soundGain->setValue(100);
    m_soundGain->setToolTip(tr("Своя громкость этого звука. Ctrl + колесо "
                               "над плиткой делает то же самое."));

    m_soundGainLabel = new QLabel(gainRow);
    m_soundGainLabel->setMinimumWidth(46);
    m_soundGainLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    auto *gainReset = new QToolButton(gainRow);
    gainReset->setText(QStringLiteral("⟲"));
    gainReset->setToolTip(tr("Вернуть обычную громкость"));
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

    // Громкость выше, вейвформа ниже — вплотную к кнопкам воспроизведения.
    // Так от точки перемотки до «стоп» и «пауза» рукой подать, а не через
    // всю панель.
    waveLayout->addWidget(gainRow);
    waveLayout->addWidget(m_waveform);
    m_waveformArea->hide();
    root->addWidget(m_waveformArea);

    // --- транспорт и громкости в одной строке ------------------------------
    auto *bottom = new QWidget(central);
    m_bottomBar = bottom;
    auto *bottomLayout = new QHBoxLayout(bottom);
    bottomLayout->setContentsMargins(8, 2, 8, 2);
    bottomLayout->setSpacing(4);

    m_playPause = toolButton(QStringLiteral("media-playback-start"),
                             tr("Играть выбранный звук"), bottom);
    m_playPause->setIconSize({26, 26});

    QToolButton *stopButton = toolButton(QStringLiteral("media-playback-stop"),
                                         tr("Остановить всё"), bottom);
    stopButton->setIconSize({26, 26});
    connect(stopButton, &QToolButton::clicked, this, &MainWindow::stopAll);

    m_loopButton = toolButton(QStringLiteral("media-playlist-repeat"),
                              tr("Повторять звук по кругу"), bottom, tr("↻"));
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
    // Не start(): тик заводится по надобности и сам останавливается,
    // когда делать нечего. Раньше он работал круглосуточно — шестьдесят
    // пробуждений в секунду на пустом окне, в котором ничего не играет.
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

    // --- сетка -------------------------------------------------------------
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
            this, tr("Картинка для «%1»").arg(sound->title()),
            sound->imagePath().isEmpty() ? QDir::homePath() : sound->imagePath(),
            tr("Картинки (*.png *.jpg *.jpeg *.webp *.gif *.bmp);;Все файлы (*)"));

        // Пустой выбор — отмена, а не «убрать». Убирают крестиком в том
        // же меню, иначе случайное «Отмена» стирало бы картинку.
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

    // Прослушивание себе: собеседник в этот момент не слышит ничего.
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
        statusBar()->showMessage(tr("Прослушивание «%1» — только тебе").arg(sound->title()), 3000);
    });

    connect(m_grid, &SoundGrid::gainStepRequested, this, [this](const QString &path, int step) {
        const int index = m_library->indexOfPath(path);
        Sound *sound = m_library->soundAt(index);
        if (!sound) {
            return;
        }
        // qRound, а не int: обрезание дробной части давало дрейф —
        // 0.95f × 100 это 94.99999, и шаг считался от 94, тогда как на
        // плитке рисовалось округлённое 95. Отсюда и брались значения
        // вроде 99 % при шаге в пять.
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
        statusBar()->showMessage(tr("Громкость «%1»: %2 %").arg(sound->title()).arg(percent), 2500);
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

    // Готовая фраза проходит тем же путём, что и обычный звук: декодер,
    // движок, раздельные громкости, красная кнопка. Ничего отдельного
    // для речи писать не пришлось.
    connect(m_speech, &Speech::ready, this, [this](const QString &wav) {
        // forget() здесь звать нельзя: он обрывает декодирование, которое
        // только что началось, и фраза уходит в тишину. Кэш почистится
        // сам, когда файл перезапишется следующей фразой — путь тот же,
        // поэтому запись в кэше просто обновится.
        m_decoder->forget(wav.toStdString());
        AudioDataPtr data = m_decoder->acquire(wav.toStdString());
        // Голоса выдают разный уровень: SAM почти на 12 дБ громче
        // espeak. Без выравнивания переключение голоса меняло бы
        // громкость в эфире, и собеседник получал бы это внезапно.
        m_speechVoice = m_engine->play(data, 0, m_speech->currentVoiceGain());
    });
    connect(m_speech, &Speech::failed, this, [this](const QString &reason) {
        statusBar()->showMessage(reason, 8000);
    });

    connect(m_modeButton, &QToolButton::toggled, this, [this](bool broadcast) {
        // Плавное проявление новой половины: мгновенная подмена
        // выглядела как рывок, а не как переезд в другой инструмент.
        QWidget *page = m_pages->widget(broadcast ? 1 : 0);
        auto *fade = new QGraphicsOpacityEffect(page);
        page->setGraphicsEffect(fade);

        auto *animation = new QPropertyAnimation(fade, "opacity", this);
        animation->setDuration(200);
        animation->setStartValue(0.0);
        animation->setEndValue(1.0);
        animation->setEasingCurve(QEasingCurve::OutCubic);
        connect(animation, &QPropertyAnimation::finished, page, [page] {
            // Эффект снимаем: он перерисовывает виджет через буфер и
            // без нужды тормозит анимацию плиток.
            page->setGraphicsEffect(nullptr);
        });
        animation->start(QAbstractAnimation::DeleteWhenStopped);

        m_pages->setCurrentIndex(broadcast ? 1 : 0);
        // Частый опрос графа нужен, только когда на ретранслятор смотрят.
        m_router->setWatching(broadcast);
        // Поиск и режим правки относятся к саундпаду — в ретрансляторе
        // им делать нечего.
        // Режим — это отдельный инструмент, а не вкладка внутри саундпада.
        // Поэтому вместе со страницей уезжает всё, что относится к звукам:
        // поиск, добавление файлов, правка, вейвформа и панель громкости.
        m_search->setVisible(!broadcast);
        m_topSpacer->setVisible(broadcast);
        m_editButton->setVisible(!broadcast);
        m_addButton->setVisible(!broadcast);
        m_folderButton->setVisible(!broadcast);
        // Панель воспроизведения в ретрансляторе обычно не нужна, но
        // если звук саундпада ещё играет — без неё его нечем остановить.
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
            ? tr("☢ Красная кнопка активирована — громкость ×%1")
                  .arg(int(VolumePanel::kNuclearGain))
            : tr("Красная кнопка выключена"), 5000);
    });

    connect(m_tick, &QTimer::timeout, this, &MainWindow::onTick);
    connect(m_virtualMic, &VirtualMic::statusChanged,
            this, &MainWindow::onVirtualMicStatusChanged);

    // Состояние микрофона зависит от звукового графа, а тот уже под
    // наблюдением. Раньше его переспрашивали по таймеру, запуская pactl
    // каждые две секунды, — та самая схема, которую мы выкорчевали из
    // ретранслятора, просто в другом месте.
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

    // Ядерный режим намеренно не восстанавливаем: включённым его забывают.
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

    // Строка речи открывается сразу, если её так и оставили.
    if (m_settings->speechBarOpen()) {
        m_speechButton->setChecked(true);
    }

    onVirtualMicStatusChanged();

    // --- клавиши, которые экономят движения --------------------------------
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
    // Единственный механизм глобальных клавиш — своя служба. Портал xdg
    // отсюда убран: он клавишу ЗАБИРАЕТ, из-за чего ею нельзя печатать,
    // на отдельные звуки клавиши через него не повесить, и вдобавок
    // приложение зависело от того, что настроено в KDE.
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

    // Звуки с клавишами прогреваем заранее.
    //
    // Их запускают, не выбирая в списке, поэтому обычный прогрев по
    // выделению до них не доходит — и первое нажатие ждало чтения файла
    // с диска. Замер: холодный файл отдаёт первый звук через 35 мс,
    // прогретый — мгновенно.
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

    // Клавиша привязана к пути, а переименование звука переименовывает
    // файл. Без переноса бинд остался бы висеть на несуществующем пути
    // и молча перестал бы работать.
    bindings.insert(prefix + newPath, combo);
    m_settings->setHotkeyBindings(bindings);
    applyHotkeyBindings();
}

// ---------------------------------------------------------------------------
// Содержимое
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
                              m_library->categories(), counts, tr("Все"));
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

    // Ползунок показывает громкость именно выбранного звука.
    {
        const int percent = int(sound->gain() * 100 + 0.5f);
        QSignalBlocker blocker(m_soundGain);
        m_soundGain->setValue(percent);
        m_soundGainLabel->setText(QStringLiteral("%1 %").arg(percent));
    }

    // Прогреваем заранее: к моменту нажатия звук уже в памяти.
    m_shownData = m_decoder->acquire(sound->path().toStdString());
    m_waveform->setAudioData(m_shownData);
    ensureTicking();
}

int MainWindow::currentSoundIndex() const
{
    return m_library->indexOfPath(m_grid->selectedPath());
}

// ---------------------------------------------------------------------------
// Воспроизведение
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

    // В ядерном режиме персональная громкость звука не применяется:
    // она подгоняет тихие записи под остальные, а здесь задача ровно
    // обратная — выдать всё на одном предельном уровне.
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

    // В ядерном режиме персональная громкость не в деле — там всё звучит
    // на одном предельном уровне, и трогать играющее нельзя.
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
        // Играющий перематываем непрерывно, прямо во время ведения.
        m_engine->seek(m_currentVoice, positionMs * kSampleRate / 1000);
        if (m_paused) {
            togglePause();
        }
        return;
    }

    // Остановленный запускаем один раз, когда отпустили.
    if (finished) {
        playSound(shown, positionMs);
    }
}

// ---------------------------------------------------------------------------
// Редактирование
// ---------------------------------------------------------------------------

void MainWindow::setEditMode(bool on)
{
    m_editMode = on;
    m_grid->setEditMode(on);

    if (on) {
        stopAll();
        statusBar()->showMessage(
            tr("Режим редактирования: тащи плитки мышью, двойной щелчок — "
               "переименовать, правая кнопка — меню"), 8000);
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

    // История как в командной строке: свежее сверху, повторы не плодятся.
    m_speechHistory.removeAll(text);
    m_speechHistory.prepend(text);
    while (m_speechHistory.size() > 10) {
        m_speechHistory.removeLast();
    }
    m_settings->setSpeechHistory(m_speechHistory);

    // Стоим НА свежей записи, а не под ней. Сказанная фраза остаётся в
    // поле, и она же лежит первой в истории — при позиции −1 первое
    // нажатие вверх подставляло ровно тот же текст, и выглядело это как
    // будто стрелка не работает с первого раза.
    m_speechHistoryPos = 0;
    m_speechDraft.clear();

    m_speech->say(text);
    m_speechInput->selectAll(); // повторить или переписать — одним движением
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
        this, tr("Переименовать звук"),
        tr("Новое имя (файл на диске тоже переименуется):"),
        QLineEdit::Normal, sound->title(), &ok);

    if (!ok || name.trimmed().isEmpty()) {
        return;
    }

    QString error;
    QString newPath;
    if (!m_library->renameSound(index, name, &error, &newPath)) {
        QMessageBox::warning(this, tr("Не переименовалось"), error);
        return;
    }

    // Путь спрашиваем у библиотеки, а не у sound: renameSound() внутри
    // делает rescan(), и прежний объект к этому моменту уже уничтожен.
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
        QMessageBox::information(this, tr("Некуда переносить"),
            tr("Других папок пока нет. Создай подпапку в папке со звуками."));
        return;
    }

    bool ok = false;
    const QString target = QInputDialog::getItem(
        this, tr("Переместить звук"), tr("В какую категорию:"), options, 0, false, &ok);
    if (!ok || target.isEmpty()) {
        return;
    }

    const int index = m_library->indexOfPath(path);
    const QString category =
        (target == SoundLibrary::rootCategoryLabel()) ? QString() : target;

    if (!m_library->moveToCategory(index, category)) {
        QMessageBox::warning(this, tr("Не получилось"),
            tr("Файл с таким именем уже есть в «%1».").arg(target));
    }
}

void MainWindow::createCategory()
{
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, tr("Новая категория"),
        tr("Название (в папке со звуками появится подпапка):"),
        QLineEdit::Normal, QString(), &ok);

    const QString trimmed = name.trimmed();
    if (!ok || trimmed.isEmpty()) {
        return;
    }
    if (trimmed.contains(QLatin1Char('/'))) {
        QMessageBox::warning(this, tr("Не получилось"),
                             tr("В названии папки не может быть косой черты."));
        return;
    }

    const QString path = m_library->rootPath() + QLatin1Char('/') + trimmed;
    if (QFileInfo::exists(path)) {
        QMessageBox::warning(this, tr("Не получилось"),
                             tr("Папка «%1» уже есть.").arg(trimmed));
        return;
    }
    if (!QDir().mkpath(path)) {
        QMessageBox::warning(this, tr("Не получилось"),
                             tr("Не удалось создать папку на диске."));
        return;
    }

    m_library->rescan();
    m_category->setCurrentCategory(trimmed);
    refreshGrid();
    statusBar()->showMessage(tr("Категория «%1» создана.").arg(trimmed), 5000);
}

void MainWindow::onCategoryRenameRequested(const QString &category)
{
    bool ok = false;
    const QString name = QInputDialog::getText(
        this, tr("Переименовать категорию"),
        tr("Новое имя (папка на диске тоже переименуется):"),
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
        QMessageBox::warning(this, tr("Не переименовалось"), error);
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
// Точки старта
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
        this, tr("Точка старта"), tr("Как назовём это место?"), QLineEdit::Normal,
        tr("Точка %1").arg(sound->cuePoints().size() + 1), &ok);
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
        this, tr("Точка старта"), tr("Новое имя:"), QLineEdit::Normal,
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
// Периодические задачи
// ---------------------------------------------------------------------------

void MainWindow::onTick()
{
    m_engine->collectGarbage();

    // Панель управления звуком появляется и исчезает вместе с
    // воспроизведением, пока мы в ретрансляторе.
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
            // Голос ещё не подхвачен realtime-потоком. Это не «доиграл»,
            // а «не начал»: между командой и первым квантом движка
            // позиции просто нет.
            //
            // Ждём не дольше секунды: если за это время голос так и не
            // появился, значит он и правда не запустился.
            if (QDateTime::currentMSecsSinceEpoch() - m_voiceStartedAt < 1000) {
                return;
            }
        }

        if (pos < 0) {
            const int finished = m_currentSound;
            stopAll();
            // Повтор запускаем после stopAll: тот сбрасывает состояние,
            // и запуск до него потерялся бы.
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
        // Сравниваем с текущей, а не с нулём: файл могли заменить другим под
        // тем же именем, и тогда на плитке осталось бы время прежней записи.
        sound->setDurationMs(m_shownData->durationMs());
        // Точечно, без пересборки: она двигала плитки под курсором и
        // съедала каждый четвёртый щелчок.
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
            // Один обязательный кадр после завершения: без него на экране
            // навсегда оставалась предпоследняя, обрезанная волна.
            m_waveformFinal = true;
            m_waveform->update();
        }
    }

    // Есть ли ещё ради чего просыпаться.
    const bool waveformGrowing = m_shownData && !m_shownData->isComplete();
    const bool anythingLive = m_currentVoice != 0 || m_previewVoice != 0
                           || m_speechVoice != 0 || m_engine->isPlaying();

    if (!waveformGrowing && !anythingLive) {
        // Последний сбор мусора — и спать. Отыгравшие голоса освобождаются
        // здесь, в потоке интерфейса: в realtime-потоке этого делать нельзя.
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
        // Первый шаг вверх — прячем черновик, чтобы было куда вернуться.
        if (m_speechHistoryPos < 0) {
            m_speechDraft = m_speechInput->text();
        }
        if (m_speechHistoryPos + 1 < m_speechHistory.size()) {
            ++m_speechHistoryPos;
        }
    } else {
        if (m_speechHistoryPos < 0) {
            return true; // ниже черновика ничего нет
        }
        --m_speechHistoryPos;
    }

    m_speechInput->setText(m_speechHistoryPos < 0
                           ? m_speechDraft
                           : m_speechHistory.at(m_speechHistoryPos));
    // Курсор в конец, а не выделение: обычно фразу дописывают, а не
    // заменяют целиком — иначе первая же буква стёрла бы её.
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
        // Звук могли удалить, а клавиша осталась. Молчим: ругаться
        // всплывашкой посреди игры — худшее, что тут можно сделать.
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
        ? tr("Устройство «Pipecast Microphone» на месте. Выбери его в Discord или в игре.")
        : tr("Настройки → Дополнительно → «Починить виртуальный микрофон»."));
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
    // Одно окно на всё приложение: второе такое же только запутало бы,
    // да и качать один звук дважды незачем.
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
        // Плитки и карточки рисуют себя сами и про таблицу стилей не
        // знают — им нужен явный пинок.
        m_category->applyStyle();
        update();
        m_grid->viewport()->update();
    });

    dialog.exec();

    m_volumes->setMonitorEnabled(m_settings->monitorEnabled());
    applyVolumes();
}

// ---------------------------------------------------------------------------
// Окно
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
        ? tr("Не удалось добавить ни одного файла")
        : tr("Добавлено звуков: %1").arg(imported.size()), 5000);

    event->acceptProposedAction();
}

} // namespace sp
