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
    setWindowTitle(tr("Settings"));
    // A list on the left rather than tabs along the top: there are four
    // sections already, and at this width tab captions start crowding each
    // other and getting cut off.
    setFaceType(KPageDialog::List);
    setStandardButtons(QDialogButtonBox::Close);
    connect(button(QDialogButtonBox::Close), &QPushButton::clicked,
            this, &QDialog::accept);

    // Every section sits in a scroll area. The window stays one size no
    // matter how much a section holds: it used to grow along with the
    // number of assigned sounds and stopped fitting on the screen.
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

    page(buildSoundsPage(),     tr("Sounds"),     QStringLiteral("folder-music"));

    // The keys are a page like any other. They were a separate window
    // right up until someone tried to change a single key and had to close
    // two windows in a row afterwards.
    auto *keys = new ShortcutsPage(m_settings, m_hotkeys, this);
    connect(keys, &ShortcutsPage::bindingsChanged,
            this, &SettingsDialog::hotkeyBindingsChanged);
    page(keys,                  tr("Keys"),       QStringLiteral("input-keyboard"));

    page(buildAppearancePage(), tr("Appearance"), QStringLiteral("preferences-desktop-theme"));
    page(buildMicrophonePage(), tr("Microphone"), QStringLiteral("audio-input-microphone"));

    refreshSourceList();
    refreshMicStatus();

    // There is deliberately no timer here. The microphone's state only
    // changes along with the audio graph, and PipeWireGraph watches that
    // and reports changes itself. Polling every two seconds cost 33 ms of
    // starting two processes and learned nothing new.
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

    // --- the folder --------------------------------------------------------
    auto *folderGroup = new QGroupBox(tr("Sounds folder"), page);
    auto *folderLayout = new QVBoxLayout(folderGroup);

    auto *row = new QHBoxLayout;
    m_folderEdit = new QLineEdit(m_settings->soundFolder(), folderGroup);
    m_folderEdit->setReadOnly(true);

    auto *browse = new QPushButton(tr("Choose…"), folderGroup);
    connect(browse, &QPushButton::clicked, this, &SettingsDialog::chooseFolder);

    row->addWidget(m_folderEdit, 1);
    row->addWidget(browse);
    row->addWidget(helpButton(
        tr("Subfolders become tabs.\n\n"
           "Files can simply be copied into this folder — they appear by "
           "themselves, there is no need to drag them into the window."), folderGroup));
    folderLayout->addLayout(row);

    layout->addWidget(folderGroup);

    // --- playback ----------------------------------------------------------
    auto *playGroup = new QGroupBox(tr("Playback"), page);
    auto *playLayout = new QVBoxLayout(playGroup);

    m_singleBox = new QCheckBox(tr("One sound at a time"), playGroup);
    m_singleBox->setChecked(m_settings->singleSoundMode());
    m_singleBox->setToolTip(tr("A new sound stops the previous one. "
                               "Without this, sounds pile up on top of each other."));
    connect(m_singleBox, &QCheckBox::toggled, this, [this](bool on) {
        m_settings->setSingleSoundMode(on);
    });
    playLayout->addWidget(m_singleBox);

    m_monitorBox = new QCheckBox(tr("Hear the sounds yourself"), playGroup);
    m_monitorBox->setChecked(m_settings->monitorEnabled());
    m_monitorBox->setToolTip(tr("Play the sound into your own headphones alongside "
                                "sending it to the other end."));
    connect(m_monitorBox, &QCheckBox::toggled, this, [this](bool on) {
        m_settings->setMonitorEnabled(on);
    });
    playLayout->addWidget(m_monitorBox);

    layout->addWidget(playGroup);

    // --- the tray ----------------------------------------------------------
    auto *trayGroup = new QGroupBox(tr("When the window is closed"), page);
    auto *trayLayout = new QHBoxLayout(trayGroup);

    auto *trayBox = new QCheckBox(tr("Keep running in the tray"), trayGroup);
    trayBox->setChecked(m_settings->keepInTray());
    connect(trayBox, &QCheckBox::toggled, this, [this](bool on) {
        m_settings->setKeepInTray(on);
    });
    trayLayout->addWidget(trayBox, 1);
    trayLayout->addWidget(helpButton(
        tr("The keys go on playing sounds, and the relay stays on air if it was "
           "on — the icon then carries a green dot.\n\n"
           "A click on the icon brings the window back. To end the program, "
           "choose \"Quit\" in its menu.\n\n"
           "On a desktop without a tray, closing the window always ends the "
           "program."), trayGroup));
    layout->addWidget(trayGroup);

    layout->addStretch(1);
    return page;
}

QWidget *SettingsDialog::buildAppearancePage()
{
    auto *page = new QWidget(this);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);

    // --- the look ----------------------------------------------------------
    auto *lookGroup = new QGroupBox(tr("Appearance"), page);
    auto *lookLayout = new QVBoxLayout(lookGroup);

    auto *schemeRow = new QHBoxLayout;
    schemeRow->setSpacing(8);
    schemeRow->addWidget(new QLabel(tr("Colour"), lookGroup));

    // Swatches rather than a list of names: colour is chosen by eye.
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
        // The background is set to the scheme's colour directly: that is
        // the swatch. A border marks the chosen one — without it there is
        // no telling what is pressed.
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
        tr("The colour takes part in hovering, pressing, selection and the glow "
           "of the tile that is playing — every shade is derived from the main "
           "one.\n\n"
           "The background and the text come from the desktop theme and are not "
           "changed by the scheme: the application should stay in keeping with "
           "both dark and light surroundings."), lookGroup));
    lookLayout->addLayout(schemeRow);

    // --- the tile style ---
    auto *styleRow = new QHBoxLayout;
    styleRow->addWidget(new QLabel(tr("Tiles"), lookGroup));

    auto *styleBox = new QComboBox(lookGroup);
    styleBox->addItem(tr("As rows"), QStringLiteral("rows"));
    styleBox->addItem(tr("As squares with pictures"), QStringLiteral("squares"));
    styleBox->setCurrentIndex(std::max(0, styleBox->findData(m_settings->tileStyle())));

    connect(styleBox, &QComboBox::currentIndexChanged, this, [this, styleBox](int index) {
        const QString style = styleBox->itemData(index).toString();
        m_settings->setTileStyle(style);
        Q_EMIT tileStyleChanged(style);
    });

    styleRow->addWidget(styleBox, 1);
    styleRow->addWidget(helpButton(
        tr("As rows — the name across the full width, markers on the right. "
           "Better when there are many sounds and you tell them apart by "
           "name.\n\n"
           "As squares — large buttons with pictures, like the pads on things "
           "such as Voicemod. Better when there are a couple of dozen sounds and "
           "you recognise them by sight.\n\n"
           "A picture is set on each sound separately: editing mode, right-click "
           "a tile → \"Picture…\". Where there is no picture, the first letter of "
           "the name is drawn."), lookGroup));
    lookLayout->addLayout(styleRow);

    // --- the language ---
    //
    // Applied on the next start rather than immediately. Qt hands the
    // translation to a widget at the moment its text is set, so switching
    // on the fly would only reach whatever is created afterwards — half
    // the window in one language and half in the other is worse than an
    // honest "restart it".
    auto *langRow = new QHBoxLayout;
    langRow->addWidget(new QLabel(tr("Language"), lookGroup));

    auto *langBox = new QComboBox(lookGroup);
    langBox->addItem(tr("As in the system"), QString());
    // The names of the languages are deliberately not translated: someone
    // who has landed in a language they cannot read has to be able to find
    // their own in the list.
    langBox->addItem(QStringLiteral("English"), QStringLiteral("en"));
    langBox->addItem(QStringLiteral("Русский"), QStringLiteral("ru"));
    langBox->setCurrentIndex(std::max(0, langBox->findData(m_settings->language())));

    connect(langBox, &QComboBox::currentIndexChanged, this, [this, langBox](int index) {
        const QString code = langBox->itemData(index).toString();
        if (code == m_settings->language()) {
            return;
        }
        m_settings->setLanguage(code);
        QMessageBox::information(this, tr("Language"),
            tr("The language changes the next time Pipecast starts."));
    });

    langRow->addWidget(langBox, 1);
    langRow->addWidget(helpButton(
        tr("The program is written in English, and the other languages are "
           "translations of it.\n\n"
           "\"As in the system\" takes the language of the desktop. If there is "
           "no translation for it, the English original is shown."), lookGroup));
    lookLayout->addLayout(langRow);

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

    // The microphone's state and its repair. This used to sit under
    // "Advanced" along with everything else — now it has a page of its
    // own, because people look here exactly when something is wrong.
    auto *advancedGroup = new QGroupBox(tr("Virtual microphone"), page);
    auto *advancedLayout = new QVBoxLayout(advancedGroup);

    m_micStatus = new QLabel(advancedGroup);
    m_micStatus->setWordWrap(true);
    advancedLayout->addWidget(m_micStatus);

    // --- which microphone goes on the air ----------------------------------
    //
    // This choice exists because one day it turned out to be wrong and
    // nobody knew. For six months raw audio from the hardware went on the
    // air with no noise suppression: the user listened to themselves
    // through the processing and was sure the other end heard the same
    // thing. What they heard was the clatter of a keyboard.
    //
    // So this is not just a list: what is going on the air right now is
    // visible — a silent substitution must never be possible again.
    auto *sourceCaption = new QLabel(tr("The voice on the air comes from here:"), advancedGroup);
    advancedLayout->addWidget(sourceCaption);

    m_micSource = new QComboBox(advancedGroup);
    m_micSource->setToolTip(tr("Processed sources are shown first."));
    advancedLayout->addWidget(m_micSource);

    m_micLive = new QLabel(advancedGroup);
    m_micLive->setWordWrap(true);
    m_micLive->setEnabled(false);
    advancedLayout->addWidget(m_micLive);

    auto *sourceRow = new QHBoxLayout;
    m_micApply = new QPushButton(tr("Apply and restart the bridge"), advancedGroup);
    connect(m_micApply, &QPushButton::clicked, this, &SettingsDialog::applyMicSource);

    auto *rescan = new QPushButton(tr("Refresh the list"), advancedGroup);
    connect(rescan, &QPushButton::clicked, this, &SettingsDialog::refreshSourceList);

    sourceRow->addWidget(m_micApply, 1);
    sourceRow->addWidget(rescan);
    sourceRow->addWidget(helpButton(
        tr("Pipecast takes audio from here and hands it to its own virtual "
           "microphone, the one you choose in Discord or in a game.\n\n"
           "If you have noise suppression or other processing set up, what you "
           "should choose is ITS output rather than the hardware itself. "
           "Otherwise you will hear yourself processed while the other end hears "
           "you raw, along with everything the processing takes out.\n\n"
           "Changing the source restarts the bridge: the microphone disappears "
           "for a second, so do not do it in the middle of a conversation."), advancedGroup));
    advancedLayout->addLayout(sourceRow);

    auto *line = new QFrame(advancedGroup);
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Sunken);
    advancedLayout->addWidget(line);

    m_repairButton = new QPushButton(tr("Repair the virtual microphone"), advancedGroup);
    connect(m_repairButton, &QPushButton::clicked, this, &SettingsDialog::repairVirtualMic);
    advancedLayout->addWidget(m_repairButton);

    layout->addWidget(advancedGroup);
    layout->addStretch(1);
    return page;
}

void SettingsDialog::chooseFolder()
{
    const QString dir = QFileDialog::getExistingDirectory(
        this, tr("Sounds folder"), m_settings->soundFolder());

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
            ? tr("%1  ·  processed").arg(source.description)
            : source.description;
        m_micSource->addItem(label, source.name);
        m_micSource->setItemData(m_micSource->count() - 1, source.name, Qt::ToolTipRole);
    }

    const int index = m_micSource->findData(configured);
    if (index >= 0) {
        m_micSource->setCurrentIndex(index);
        m_micLive->setText(tr("On the air right now: %1").arg(m_micSource->itemText(index)));
    } else if (configured.isEmpty()) {
        m_micLive->setText(tr("No source is set — the system default is used."));
    } else {
        // The recorded source is not in the system: the device was
        // unplugged or renamed. The voice then goes nowhere, and that has
        // to be known at once rather than from the other end telling
        // you.
        m_micSource->addItem(tr("%1  ·  not found").arg(configured), configured);
        m_micSource->setCurrentIndex(m_micSource->count() - 1);
        m_micLive->setText(tr("\"%1\" is recorded, but it is not in the system right now.")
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
        this, tr("Change the microphone"),
        tr("\"%1\" will go on the air.\n\n"
           "The bridge will restart, and the microphone will disappear for a "
           "second. If you are in a conversation right now, better wait.")
            .arg(m_micSource->currentText()),
        QMessageBox::Yes | QMessageBox::No);

    if (answer != QMessageBox::Yes) {
        return;
    }

    QString error;
    if (!VirtualMic::setConfiguredSource(name, &error)) {
        QMessageBox::warning(this, tr("It did not work"), error);
        return;
    }
    if (!VirtualMic::restartBridge(&error)) {
        QMessageBox::warning(this, tr("The bridge did not restart"), error);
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

    // The button is wanted exactly when something is broken. When
    // everything works, it only tempts you to press it and break it.
    m_repairButton->setEnabled(status != VirtualMic::Status::Ready);
}

void SettingsDialog::repairVirtualMic()
{
    const QString source = VirtualMic::defaultSource();

    const auto answer = QMessageBox::question(
        this, tr("Repair the microphone"),
        tr("Reinstall the virtual microphone's services?\n\n"
           "The audio will not be interrupted — PipeWire is not restarted."),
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
        QMessageBox::information(this, tr("Done"),
            tr("The virtual microphone has been reinstalled.\n\n"
               "Choose \"Pipecast Microphone\" in Discord or in a game."));
    } else {
        QMessageBox::warning(this, tr("It did not work"), error);
    }
}

} // namespace sp
