#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QString>

class QTimer;

namespace sp {

class BroadcastMixer;
class PipeWireGraph;
class Settings;

/// Одно звучащее приложение в списке ретранслятора.
struct AudioApp {
    QString key;      ///< устойчивый ключ (имя приложения) — по нему исключения
    QString label;    ///< что показать человеку
    int     streams = 0;
    /// Разрешён ли эфир этому приложению. По умолчанию нет.
    bool    allowed = false;
    bool    live = false; ///< сейчас реально подключено в эфир
};

/// Ретранслятор: отправляет звук приложений в виртуальный микрофон.
///
/// Работает не через монитор системного вывода, а раздвоением потоков.
/// Это принципиально: в мониторе всё уже смешано, и вычесть оттуда
/// Discord невозможно — собеседники слышали бы собственное эхо, а ты
/// свой голос из самопрослушки EasyEffects.
///
///     Firefox ─┬→ колонки (как обычно)
///              └→ pipecast_broadcast → pipecast_mic_sink → микрофон
///     Discord ─X  (в исключениях — только в колонки)
///
/// Громкость шины следует за системной, поэтому собеседник слышит ровно
/// то же, что и ты: выкрутил до 40% — у него 40%.
class BroadcastRouter : public QObject {
    Q_OBJECT

public:
    explicit BroadcastRouter(Settings *settings, QObject *parent = nullptr);
    ~BroadcastRouter() override;

    bool isEnabled() const { return m_enabled; }
    void setEnabled(bool on);

    /// Смотрит ли пользователь на страницу ретранслятора.
    ///
    /// Раньше от этого зависела частота опроса графа. Опроса больше нет —
    /// граф присылает изменения сам, — так что метод остался только чтобы
    /// обновить список при заходе на страницу.
    void setWatching(bool on);

    /// Что звучит прямо сейчас, вместе с состоянием исключений.
    QList<AudioApp> apps() const;

    /// Уровень эфира по умолчанию — подобран на слух, совпадает с тем,
    /// что слышишь сам.
    static constexpr int kDefaultLevel = 100;

    /// Уровень эфира в процентах.
    int level() const;
    void setLevel(int percent);

    void setAllowed(const QString &key, bool allowed);
    bool isAllowed(const QString &key) const;

Q_SIGNALS:
    void appsChanged();
    /// Граф PipeWire изменился. Пробрасывается наружу, чтобы всё
    /// остальное, что зависит от состояния звуковой системы, не заводило
    /// собственных опросов: живое зеркало графа в приложении одно.
    void graphChanged();
    /// Текущий пик сигнала в эфире, 0…1. Приходит несколько раз в секунду.
    void levelChanged(float peak);
    void enabledChanged(bool on);
    void failed(const QString &reason);

private:
    /// Пересобрать список приложений и связи по текущему состоянию графа.
    /// Вызывается не по таймеру, а когда PipeWire сообщил об изменении.
    void rebuild();

    /// Наши собственные узлы, которые нельзя пускать в эфир: иначе звуки
    /// саундпада задвоятся, а голос уйдёт петлёй.
    static bool isOwnNode(const QString &nodeName, const QString &appName);

    Settings       *m_settings = nullptr;
    PipeWireGraph  *m_graph = nullptr;
    /// Узел, через который проходит эфир. Не системное устройство —
    /// именно поэтому его нет в списке наушников.
    BroadcastMixer *m_mixer = nullptr;
    /// Обновление показометра. Единственный таймер в ретрансляторе, и он
    /// живёт ТОЛЬКО пока идёт эфир. Уровень — величина непрерывная, на неё
    /// нельзя подписаться: она меняется каждый квант звука, и вопрос лишь
    /// в том, как часто её показывать глазу.
    QTimer         *m_meterTick = nullptr;
    bool            m_watching = false;

    bool m_enabled = false;

    QSet<QString>       m_allowed;
    QHash<QString, AudioApp> m_apps;
};

} // namespace sp
