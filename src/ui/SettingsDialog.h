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

/// Настройки.
///
/// Одно окно с боковым списком разделов. Раньше это был плоский диалог,
/// из которого «Клавиши…» открывали ВТОРОЕ окно поверх первого: чтобы
/// поменять одну клавишу, приходилось закрывать два окна подряд. Теперь
/// клавиши — такой же раздел, как остальные.
///
/// Настройки применяются сразу, кнопки «Применить» нет намеренно: любое
/// переключение здесь мгновенно и обратимо, а лишний шаг только заставил
/// бы гадать, сохранилось ли.
class SettingsDialog : public KPageDialog {
    Q_OBJECT

public:
    SettingsDialog(Settings *settings, VirtualMic *virtualMic, DecodeManager *decoder,
                   HotkeyClient *hotkeys, QWidget *parent = nullptr);

Q_SIGNALS:
    void soundFolderChanged(const QString &path);
    void virtualMicChanged();
    /// Клавиши переназначили — их надо перечитать и отправить службе.
    void hotkeyBindingsChanged();
    /// Схема поменялась — нарисованное вручную надо обновить.
    void appearanceChanged();
    /// Вид плиток переключили.
    void tileStyleChanged(const QString &style);

private Q_SLOTS:
    void refreshMicStatus();
    void repairVirtualMic();
    void chooseFolder();
    void applyMicSource();
    void refreshSourceList();

private:
    /// Разделы. Каждый — отдельная страница в боковом списке.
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
