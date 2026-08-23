#pragma once

#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>

#include <mutex>

struct pw_thread_loop;
struct pw_context;
struct pw_core;
struct pw_registry;
struct pw_proxy;
/// Объявляем в глобальном пространстве: внутри namespace sp компилятор
/// завёл бы отдельный тип sp::spa_dict, и обратные вызовы PipeWire
/// перестали бы подходить по сигнатуре.
struct spa_dict;

namespace sp {

/// Живое зеркало звукового графа PipeWire.
///
/// Раньше на этом месте стоял таймер: раз в секунду запускался процесс
/// `pw-dump`, отдавал семьсот килобайт JSON с описанием всей звуковой
/// системы, мы вычитывали оттуда три нужные строчки и выбрасывали
/// остальное. Через секунду — заново, независимо от того, изменилось
/// что-нибудь или нет.
///
/// Здесь всё наоборот. Мы один раз подписываемся на реестр PipeWire и
/// дальше молчим. Система сама будит нас ровно в тот момент, когда
/// появился или исчез узел, порт или связь. Ничего не происходит —
/// ничего не выполняется: ни таймеров, ни процессов, ни разбора JSON.
///
/// Связи тоже создаются напрямую через библиотеку, а не запуском
/// `pw-link` — на каждое подключение приложения к эфиру запускался
/// отдельный процесс.
///
/// Устройство потоков: обратные вызовы PipeWire приходят в своём потоке,
/// поэтому данные защищены мьютексом, а наружу уходит один сигнал
/// changed(), поставленный в очередь потока интерфейса.
class PipeWireGraph : public QObject {
    Q_OBJECT

public:
    /// Узел графа — приложение, устройство или наш приёмник.
    struct Node {
        QString appName;    ///< application.name, «Firefox»
        QString nodeName;   ///< node.name, «pipecast_broadcast»
        QString mediaClass; ///< «Stream/Output/Audio» и подобное
    };

    /// Обратные вызовы реестра. Публичные не по желанию, а по необходимости:
    /// их адреса берёт таблица событий PipeWire, живущая вне класса.
    static void onGlobal(void *data, uint32_t id, uint32_t permissions,
                         const char *type, uint32_t version,
                         const ::spa_dict *props);
    static void onGlobalRemove(void *data, uint32_t id);
    /// PipeWire отвечает на наш запрос синхронизации. По нему видно, что
    /// первичное перечисление графа закончено.
    static void onCoreDone(void *data, uint32_t id, int seq);

    explicit PipeWireGraph(QObject *parent = nullptr);
    ~PipeWireGraph() override;

    bool start(QString *error = nullptr);
    void stop();
    bool isRunning() const { return m_loop != nullptr; }

    /// Снимок узлов. Копией, а не ссылкой: граф живёт в чужом потоке.
    QHash<quint32, Node> nodes() const;

    /// Порты узла в канальном порядке: сначала левый, потом правый.
    QList<quint32> outputPorts(quint32 nodeId) const;
    QList<quint32> inputPorts(quint32 nodeId) const;

    /// Найти узел по node.name. 0 — не найден (ноль в PipeWire не выдаётся).
    quint32 findNode(const QString &nodeName) const;

    bool isLinked(quint32 outputPort, quint32 inputPort) const;

    /// Соединить и разъединить. Обе операции идут через библиотеку,
    /// синхронно с точки зрения вызывающего, но без ожидания ответа.
    void link(quint32 outputPort, quint32 inputPort);
    void unlink(quint32 outputPort, quint32 inputPort);

    /// Разорвать все связи, созданные нами. Вызывается при выходе из
    /// эфира: чужие связи при этом не трогаются.
    void unlinkAll();

Q_SIGNALS:
    /// Граф изменился. Сигналы схлопываются: пачка событий при запуске
    /// даёт один сигнал, а не двести.
    void changed();

private:
    struct Port {
        quint32 nodeId  = 0;
        bool    output  = false;
        /// Номер порта внутри узла: у стерео 0 — левый, 1 — правый.
        /// Именно по нему выстраивается канальный порядок; глобальный
        /// идентификатор для этого не годится, он выдаётся как попало.
        int     channel = -1;
    };

    /// Отметить, что состав графа поменялся, и разбудить интерфейс.
    void scheduleChanged();
    QList<quint32> portsOf(quint32 nodeId, bool output) const;

    pw_thread_loop *m_loop     = nullptr;
    pw_context     *m_context  = nullptr;
    pw_core        *m_core     = nullptr;
    pw_registry    *m_registry = nullptr;
    /// spa_hook-и, но заголовки PipeWire сюда не тащим.
    void           *m_hook     = nullptr;
    void           *m_coreHook = nullptr;

    /// Пока идёт первичное перечисление, наружу не сообщаем ничего.
    ///
    /// При подключении реестр вываливает весь граф разом — под сотню
    /// объектов. Без этой заслонки список приложений пересобирался бы
    /// восемьдесят раз подряд на пустом месте. Ждём ответа на запрос
    /// синхронизации и шлём ровно один сигнал.
    bool m_ready       = false;
    int  m_initialSeq  = 0;

    mutable std::mutex        m_mutex;
    QHash<quint32, Node>      m_nodes;
    QHash<quint32, Port>      m_ports;
    /// Связь по её идентификатору — нужен, чтобы понимать, что исчезло.
    QHash<quint32, QPair<quint32, quint32>> m_links;
    /// Быстрая проверка «есть ли связь»: (выход, вход).
    QSet<QPair<quint32, quint32>>           m_linkSet;

    /// Созданные нами связи — их и только их мы имеем право рвать.
    QHash<QPair<quint32, quint32>, pw_proxy *> m_ours;

    /// Сигнал уже поставлен в очередь: не шлём второй.
    bool m_notifyPending = false;
};

} // namespace sp
