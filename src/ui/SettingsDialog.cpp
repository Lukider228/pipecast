#include "ui/SettingsDialog.h"

#include "audio/DecodeManager.h"
#include "audio/VirtualMic.h"
#include "core/Settings.h"
#include "core/SoundLibrary.h"
#include "ui/HelpButton.h"
#include "ui/ShortcutsPage.h"
#include "ui/Theme.h"

#include <KPageWidgetItem>

#include <QApplication>
#include <QIcon>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProcess>
#include <QFrame>
#include <QPushButton>
#include <QSignalBlocker>
#include <QScrollArea>
#include <QToolButton>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace sp {

SettingsDialog::SettingsDialog(Settings *settings, VirtualMic *virtualMic,
                               DecodeManager *decoder, HotkeyClient *hotkeys,
                               QWidget *parent)
    : KPageDialog(parent)
    , m_hotkeys(hotkeys)
    , m_settings(settings)
    , m_virtualMic(virtualMic)
    , m_decoder(decoder)
{
    setWindowTitle(tr("Настройки"));
    // Список слева, а не вкладки сверху: разделов уже четыре, а заголовки
    // вкладок на такой ширине начинают тесниться и обрезаться.
    setFaceType(KPageDialog::List);
    setStandardButtons(QDialogButtonBox::Close);
    connect(button(QDialogButtonBox::Close), &QPushButton::clicked,
            this, &QDialog::accept);

    // Каждый раздел — в прокрутке. Окно остаётся одного размера, сколько
    // бы в разделе ни было содержимого: раньше оно росло вслед за числом
    // назначенных звуков и переставало помещаться на экран.
    auto page = [this](QWidget *widget, const QString &title, const QString &icon) {
        auto *scroll = new QScrollArea(this);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setWidget(widget);

        KPageWidgetItem *item = addPage(scroll, title);
        item->setIcon(QIcon::fromTheme(icon));
        return item;
    };

    page(buildSoundsPage(),     tr("Звуки"),      QStringLiteral("folder-music"));

    // Клавиши — такая же страница, как остальные. Отдельным окном они
    // были ровно до тех пор, пока кто-то не попробовал поменять одну
    // клавишу и не закрыл после этого два окна подряд.
    auto *keys = new ShortcutsPage(m_settings, m_hotkeys, this);
    connect(keys, &ShortcutsPage::bindingsChanged,
            this, &SettingsDialog::hotkeyBindingsChanged);
    page(keys,                  tr("Клавиши"),    QStringLiteral("input-keyboard"));

    page(buildAppearancePage(), tr("Оформление"), QStringLiteral("preferences-desktop-theme"));
    page(buildMicrophonePage(), tr("Микрофон"),   QStringLiteral("audio-input-microphone"));

    refreshSourceList();
    refreshMicStatus();

    // Таймера здесь нет намеренно. Состояние микрофона меняется только
    // вместе со звуковым графом, а за ним следит PipeWireGraph и сообщает
    // об изменениях сам. Опрос каждые две секунды стоил 33 мс на запуск
    // двух процессов и не узнавал ничего нового.
    connect(m_virtualMic, &VirtualMic::statusChanged,
            this, &SettingsDialog::refreshMicStatus);

    resize(720, 520);
}

QWidget *SettingsDialog::buildSoundsPage()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);

    // --- папка -------------------------------------------------------------
    auto *folderGroup = new QGroupBox(tr("Папка со звуками"), page);
    auto *folderLayout = new QVBoxLayout(folderGroup);

    auto *row = new QHBoxLayout;
    m_folderEdit = new QLineEdit(m_settings->soundFolder(), folderGroup);
    m_folderEdit->setReadOnly(true);

    auto *browse = new QPushButton(tr("Выбрать…"), folderGroup);
    connect(browse, &QPushButton::clicked, this, &SettingsDialog::chooseFolder);

    row->addWidget(m_folderEdit, 1);
    row->addWidget(browse);
    row->addWidget(helpButton(
        tr("Подпапки становятся вкладками.\n\n"
           "Файлы можно просто копировать в эту папку — они появятся сами, "
           "перетаскивать в окно не обязательно."), folderGroup));
    folderLayout->addLayout(row);

    layout->addWidget(folderGroup);

    // --- воспроизведение ---------------------------------------------------
    auto *playGroup = new QGroupBox(tr("Воспроизведение"), page);
    auto *playLayout = new QVBoxLayout(playGroup);

    m_singleBox = new QCheckBox(tr("Один звук за раз"), playGroup);
    m_singleBox->setChecked(m_settings->singleSoundMode());
    m_singleBox->setToolTip(tr("Новый звук останавливает предыдущий. "
                               "Без этого звуки накладываются друг на друга."));
    connect(m_singleBox, &QCheckBox::toggled, this, [this](bool on) {
        m_settings->setSingleSoundMode(on);
    });
    playLayout->addWidget(m_singleBox);

    m_monitorBox = new QCheckBox(tr("Слышать звуки самому"), playGroup);
    m_monitorBox->setChecked(m_settings->monitorEnabled());
    m_monitorBox->setToolTip(tr("Проигрывать звук себе в наушники параллельно "
                                "с отправкой собеседнику."));
    connect(m_monitorBox, &QCheckBox::toggled, this, [this](bool on) {
        m_settings->setMonitorEnabled(on);
    });
    playLayout->addWidget(m_monitorBox);

    layout->addWidget(playGroup);

    layout->addStretch(1);
    return page;
}

QWidget *SettingsDialog::buildAppearancePage()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);

    // --- вид ---------------------------------------------------------------
    auto *lookGroup = new QGroupBox(tr("Оформление"), page);
    auto *lookLayout = new QVBoxLayout(lookGroup);

    auto *schemeRow = new QHBoxLayout;
    schemeRow->setSpacing(8);
    schemeRow->addWidget(new QLabel(tr("Цвет"), lookGroup));

    // Образцы, а не список названий: цвет выбирают глазами.
    auto *schemeGroup = new QButtonGroup(this);
    schemeGroup->setExclusive(true);

    for (const Theme::Scheme &scheme : Theme::schemes()) {
        const QString id = QString::fromLatin1(scheme.id);
        const QColor  color(QLatin1String(scheme.hex));

        auto *swatch = new QToolButton(lookGroup);
        swatch->setCheckable(true);
        swatch->setChecked(id == m_settings->colorScheme());
        swatch->setCursor(Qt::PointingHandCursor);
        swatch->setFixedSize(28, 28);
        swatch->setToolTip(QCoreApplication::translate("Theme", scheme.name));
        // Свой фон задаём прямо цветом схемы: это и есть образец.
        // Рамка выделяет выбранный — без неё непонятно, что нажато.
        swatch->setStyleSheet(QStringLiteral(
            "QToolButton { border: 2px solid transparent; border-radius: 14px;"
            " background: %1; }"
            "QToolButton:hover { border-color: palette(mid); }"
            "QToolButton:checked { border-color: palette(text); }").arg(color.name()));

        connect(swatch, &QToolButton::clicked, this, [this, id] {
            m_settings->setColorScheme(id);
            Theme::setScheme(id);
            if (auto *app = qobject_cast<QApplication *>(QCoreApplication::instance())) {
                app->setStyleSheet(Theme::applicationStyleSheet());
                app->setPalette(Theme::tunedPalette(app->palette()));
            }
            Q_EMIT appearanceChanged();
        });

        schemeGroup->addButton(swatch);
        schemeRow->addWidget(swatch);
    }

    schemeRow->addStretch(1);
    schemeRow->addWidget(helpButton(
        tr("Цвет участвует в наведении, нажатии, выделении и подсветке "
           "играющей плитки — все оттенки выводятся из основного.\n\n"
           "Фон и текст берутся из темы рабочего стола и схемой не "
           "меняются: приложение должно оставаться к месту и в тёмном, "
           "и в светлом окружении."), lookGroup));
    lookLayout->addLayout(schemeRow);

    // --- вид плиток ---
    auto *styleRow = new QHBoxLayout;
    styleRow->addWidget(new QLabel(tr("Плитки"), lookGroup));

    auto *styleBox = new QComboBox(lookGroup);
    styleBox->addItem(tr("Строками"), QStringLiteral("rows"));
    styleBox->addItem(tr("Квадратами с картинками"), QStringLiteral("squares"));
    styleBox->setCurrentIndex(std::max(0, styleBox->findData(m_settings->tileStyle())));

    connect(styleBox, &QComboBox::currentIndexChanged, this, [this, styleBox](int index) {
        const QString style = styleBox->itemData(index).toString();
        m_settings->setTileStyle(style);
        Q_EMIT tileStyleChanged(style);
    });

    styleRow->addWidget(styleBox, 1);
    styleRow->addWidget(helpButton(
        tr("Строками — имя во всю ширину, пометки справа. Так удобнее, "
           "когда звуков много и различаешь их по названию.\n\n"
           "Квадратами — крупные кнопки с картинками, как на пультах вроде "
           "Voicemod. Так удобнее, когда звуков десятка два и узнаёшь их "
           "в лицо.\n\n"
           "Картинка ставится на каждый звук отдельно: режим правки, "
           "правой кнопкой по плитке → «Картинка…». Где картинки нет, "
           "рисуется первая буква названия."), lookGroup));
    lookLayout->addLayout(styleRow);

    layout->addWidget(lookGroup);

    layout->addStretch(1);
    return page;
}

QWidget *SettingsDialog::buildMicrophonePage()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);

    // Состояние микрофона и починка. Раньше это лежало в разделе
    // «Дополнительно» вместе со всем подряд — теперь у него своя страница,
    // потому что смотрят сюда ровно тогда, когда что-то не так.
    auto *advancedGroup = new QGroupBox(tr("Виртуальный микрофон"), page);
    auto *advancedLayout = new QVBoxLayout(advancedGroup);

    m_micStatus = new QLabel(advancedGroup);
    m_micStatus->setWordWrap(true);
    advancedLayout->addWidget(m_micStatus);

    // --- какой микрофон уходит в эфир --------------------------------------
    //
    // Этот выбор существует потому, что однажды он оказался неверным и об
    // этом никто не знал. В эфир полгода шёл сырой звук с железки, без
    // шумодава: человек слушал себя через обработку и был уверен, что
    // собеседники слышат то же самое. Услышали они стук клавиатуры.
    //
    // Поэтому здесь не просто список, а видно, что идёт в эфир прямо
    // сейчас — молчаливая подмена больше не должна быть возможной.
    auto *sourceCaption = new QLabel(tr("В эфир идёт голос отсюда:"), advancedGroup);
    advancedLayout->addWidget(sourceCaption);

    m_micSource = new QComboBox(advancedGroup);
    m_micSource->setToolTip(tr("Обработанные источники показаны первыми."));
    advancedLayout->addWidget(m_micSource);

    m_micLive = new QLabel(advancedGroup);
    m_micLive->setWordWrap(true);
    m_micLive->setEnabled(false);
    advancedLayout->addWidget(m_micLive);

    auto *sourceRow = new QHBoxLayout;
    m_micApply = new QPushButton(tr("Применить и перезапустить мост"), advancedGroup);
    connect(m_micApply, &QPushButton::clicked, this, &SettingsDialog::applyMicSource);

    auto *rescan = new QPushButton(tr("Обновить список"), advancedGroup);
    connect(rescan, &QPushButton::clicked, this, &SettingsDialog::refreshSourceList);

    sourceRow->addWidget(m_micApply, 1);
    sourceRow->addWidget(rescan);
    sourceRow->addWidget(helpButton(
        tr("Pipecast берёт звук отсюда и отдаёт его в свой виртуальный "
           "микрофон, который ты выбираешь в Discord или в игре.\n\n"
           "Если у тебя настроен шумодав или другая обработка — выбирать "
           "надо ЕЁ выход, а не саму железку. Иначе ты будешь слышать себя "
           "обработанным, а собеседники — сырым, вместе со всем, что "
           "обработка убирает.\n\n"
           "Смена источника перезапускает мост: микрофон на секунду "
           "пропадает, поэтому не делай этого посреди разговора."), advancedGroup));
    advancedLayout->addLayout(sourceRow);

    auto *line = new QFrame(advancedGroup);
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);
    advancedLayout->addWidget(line);

    m_repairButton = new QPushButton(tr("Починить виртуальный микрофон"), advancedGroup);
    connect(m_repairButton, &QPushButton::clicked, this, &SettingsDialog::repairVirtualMic);
    advancedLayout->addWidget(m_repairButton);

    layout->addWidget(advancedGroup);
    layout->addStretch(1);
    return page;
}

void SettingsDialog::chooseFolder()
{
    const QString dir = QFileDialog::getExistingDirectory(
        this, tr("Папка со звуками"), m_settings->soundFolder());

    if (dir.isEmpty() || dir == m_settings->soundFolder()) {
        return;
    }

    m_settings->setSoundFolder(dir);
    m_folderEdit->setText(dir);
    Q_EMIT soundFolderChanged(dir);
}

void SettingsDialog::refreshSourceList()
{
    const QString configured = VirtualMic::configuredSource();

    QSignalBlocker blocker(m_micSource);
    m_micSource->clear();

    for (const VirtualMic::SourceInfo &source : VirtualMic::inputSources()) {
        const QString label = source.processed
            ? tr("%1  ·  с обработкой").arg(source.description)
            : source.description;
        m_micSource->addItem(label, source.name);
        m_micSource->setItemData(m_micSource->count() - 1, source.name, Qt::ToolTipRole);
    }

    const int index = m_micSource->findData(configured);
    if (index >= 0) {
        m_micSource->setCurrentIndex(index);
        m_micLive->setText(tr("Сейчас в эфир идёт: %1").arg(m_micSource->itemText(index)));
    } else if (configured.isEmpty()) {
        m_micLive->setText(tr("Источник не задан — берётся системный по умолчанию."));
    } else {
        // Записанного источника в системе нет: устройство отключили или
        // переименовали. Голос при этом не идёт никуда, и знать об этом
        // надо сразу, а не со слов собеседника.
        m_micSource->addItem(tr("%1  ·  не найден").arg(configured), configured);
        m_micSource->setCurrentIndex(m_micSource->count() - 1);
        m_micLive->setText(tr("Записан «%1», но в системе его сейчас нет.")
                               .arg(configured));
    }
}

void SettingsDialog::applyMicSource()
{
    const QString name = m_micSource->currentData().toString();
    if (name.isEmpty() || name == VirtualMic::configuredSource()) {
        return;
    }

    const auto answer = QMessageBox::question(
        this, tr("Сменить микрофон"),
        tr("В эфир пойдёт «%1».\n\n"
           "Мост перезапустится, и микрофон на секунду пропадёт. "
           "Если ты сейчас в разговоре — лучше подожди.")
            .arg(m_micSource->currentText()),
        QMessageBox::Yes | QMessageBox::No);

    if (answer != QMessageBox::Yes) {
        return;
    }

    QString error;
    if (!VirtualMic::setConfiguredSource(name, &error)) {
        QMessageBox::warning(this, tr("Не получилось"), error);
        return;
    }
    if (!VirtualMic::restartBridge(&error)) {
        QMessageBox::warning(this, tr("Мост не перезапустился"), error);
        return;
    }

    refreshSourceList();
    refreshMicStatus();
    Q_EMIT virtualMicChanged();
}

void SettingsDialog::refreshMicStatus()
{
    const VirtualMic::Status status = m_virtualMic->check();

    QString icon;
    switch (status) {
    case VirtualMic::Status::Ready:         icon = QStringLiteral("✔"); break;
    case VirtualMic::Status::NoPassthrough: icon = QStringLiteral("⚠"); break;
    default:                                icon = QStringLiteral("✖"); break;
    }

    m_micStatus->setText(QStringLiteral("%1 %2").arg(icon, VirtualMic::describe(status)));

    // Кнопка нужна ровно тогда, когда что-то сломано. Когда всё работает,
    // она только провоцирует нажать и сломать.
    m_repairButton->setEnabled(status != VirtualMic::Status::Ready);
}

void SettingsDialog::repairVirtualMic()
{
    const QString source = VirtualMic::defaultSource();

    const auto answer = QMessageBox::question(
        this, tr("Починить микрофон"),
        tr("Переустановить сервисы виртуального микрофона?\n\n"
           "Звук при этом не прервётся — PipeWire не перезапускается."),
        QMessageBox::Yes | QMessageBox::No);

    if (answer != QMessageBox::Yes) {
        return;
    }

    m_repairButton->setEnabled(false);

    QString error;
    const bool ok = m_virtualMic->install(source, &error);

    refreshMicStatus();

    if (ok) {
        Q_EMIT virtualMicChanged();
        QMessageBox::information(this, tr("Готово"),
            tr("Виртуальный микрофон переустановлен.\n\n"
               "Выбери «Pipecast Microphone» в Discord или в игре."));
    } else {
        QMessageBox::warning(this, tr("Не получилось"), error);
    }
}

} // namespace sp
