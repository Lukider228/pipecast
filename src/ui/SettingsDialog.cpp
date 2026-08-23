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

    refreshMicStatus();

    auto *watch = new QTimer(this);
    watch->setInterval(2000);
    connect(watch, &QTimer::timeout, this, &SettingsDialog::refreshMicStatus);
    watch->start();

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
