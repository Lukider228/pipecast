#pragma once

#include <QWidget>
#include <QHash>
#include <QString>

class QCheckBox;
class QLabel;
class QPushButton;

namespace sp {

class HotkeyClient;
class Settings;

/// Всё про клавиши в одном месте: список того, что уже работает, и
/// назначение глобальных клавиш.
///
/// Страница, а не окно. Раньше настройки открывали её отдельным диалогом
/// поверх себя, и чтобы поменять одну клавишу, приходилось закрывать два
/// окна подряд. Теперь она живёт разделом внутри настроек.
///
/// Раньше глобальные клавиши назначались в «Параметрах системы» KDE, и
/// это плохо решало задачу: композитор ЗАБИРАЕТ клавишу себе, так что
/// повешенный на Num 0 «стоп всех звуков» отнимал ноль у всей системы.
/// Здесь то же самое делается через pipecast-hotkeyd — он о нажатии
/// только сообщает, и клавиша продолжает печататься.
class ShortcutsPage : public QWidget {
    Q_OBJECT

public:
    ShortcutsPage(Settings *settings, HotkeyClient *hotkeys, QWidget *parent = nullptr);

    /// Спросить клавишу нажатием. Возвращает «ctrl+82» или пустую строку,
    /// если передумали или служба молчит. Живёт здесь, а не в MainWindow,
    /// потому что клавишу спрашивают из двух мест: из этой панели и из
    /// меню плитки.
    static QString captureKey(HotkeyClient *hotkeys, QWidget *parent);

    /// Повесить клавишу на конкретный звук. Показывает диалог захвата и
    /// сохраняет результат. Возвращает true, если бинды изменились.
    static bool assignToSound(Settings *settings, HotkeyClient *hotkeys,
                              const QString &soundPath, const QString &title,
                              QWidget *parent);

Q_SIGNALS:
    /// Бинды поменялись — их надо перечитать и отправить службе.
    void bindingsChanged();

private:
    struct Row {
        QString      actionId;
        QPushButton *button = nullptr;
        QPushButton *clear  = nullptr;
    };

    QWidget *buildCheatSheet();
    QWidget *buildBindings();
    QWidget *buildSoundBindings();
    void     refreshSoundList();

    void startLearning(int rowIndex);
    void stopLearning();
    void applyBinding(int rowIndex, const QString &combo);
    void refreshRow(int rowIndex);
    void refreshStatus();
    void setControlsEnabled(bool enabled);

    Settings     *m_settings = nullptr;
    HotkeyClient *m_hotkeys  = nullptr;

    QCheckBox   *m_numLockBox  = nullptr;
    QLabel      *m_status      = nullptr;
    QLabel      *m_installHint = nullptr;
    QWidget     *m_bindingArea = nullptr;
    QWidget     *m_soundGroup  = nullptr;
    QWidget     *m_soundList   = nullptr;
    QLabel      *m_soundEmpty  = nullptr;

    QList<Row>              m_rows;
    QHash<QString, QString> m_bindings;
    int                     m_learningRow = -1;
};

} // namespace sp
