#pragma once

#include <KPageDialog>

class QCheckBox;
class QLabel;
class QComboBox;
class QLineEdit;
class QPushButton;

namespace sp {

class DecodeManager;
class HotkeyClient;
class Settings;
class VirtualMic;

/// The settings.
///
/// One window with a sidebar list of sections. This used to be a flat
/// dialog from which "Keys…" opened a SECOND window on top of the first:
/// changing a single key meant closing two windows in a row. Now the keys
/// are a section like any other.
///
/// The settings apply at once; there is deliberately no "Apply" button:
/// every switch here is instant and reversible, and an extra step would
/// only leave you guessing whether it had been saved.
class SettingsDialog : public KPageDialog {
    Q_OBJECT

public:
    SettingsDialog(Settings *settings, VirtualMic *virtualMic, DecodeManager *decoder,
                   HotkeyClient *hotkeys, QWidget *parent = nullptr);

Q_SIGNALS:
    void soundFolderChanged(const QString &path);
    void virtualMicChanged();
    /// The keys were reassigned — they have to be reread and sent to the
    /// service.
    void hotkeyBindingsChanged();
    /// The scheme changed — what is drawn by hand has to be refreshed.
    void appearanceChanged();
    /// The tile style was switched.
    void tileStyleChanged(const QString &style);

private Q_SLOTS:
    void refreshMicStatus();
    void repairVirtualMic();
    void chooseFolder();
    void applyMicSource();
    void refreshSourceList();

private:
    /// The sections. Each is a separate page in the sidebar list.
    QWidget *buildSoundsPage();
    QWidget *buildAppearancePage();
    QWidget *buildMicrophonePage();

    HotkeyClient  *m_hotkeys    = nullptr;
    Settings      *m_settings   = nullptr;
    VirtualMic    *m_virtualMic = nullptr;
    DecodeManager *m_decoder    = nullptr;

    QLineEdit   *m_folderEdit   = nullptr;
    QCheckBox   *m_monitorBox   = nullptr;
    QCheckBox   *m_singleBox    = nullptr;
    QLabel      *m_micStatus    = nullptr;
    QComboBox   *m_micSource    = nullptr;
    QLabel      *m_micLive      = nullptr;
    QPushButton *m_micApply     = nullptr;
    QPushButton *m_repairButton = nullptr;
};

} // namespace sp
