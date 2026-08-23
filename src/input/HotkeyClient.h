#pragma once

#include <QHash>
#include <QObject>
#include <QString>

class QLocalSocket;
class QTimer;

namespace sp {

/// Связь с pipecast-hotkeyd — службой сквозных горячих клавиш.
///
/// Единственный источник глобальных клавиш в Pipecast. Раньше рядом жил
/// портал xdg, но он клавишу ЗАБИРАЕТ себе — печатать ею становилось
/// нельзя, на отдельные звуки клавиши через него не вешались, и всё
/// зависело от того, что настроено в KDE. Служба же о нажатии только
/// сообщает: оно продолжает доходить до окна с фокусом.
///
/// Если службы нет, класс молча остаётся выключенным: приложение работает
/// как раньше, просто без сквозных клавиш.
class HotkeyClient : public QObject {
    Q_OBJECT

public:
    explicit HotkeyClient(QObject *parent = nullptr);

    /// Стоит ли служба в системе. Проверяется по наличию сокета.
    static bool serviceInstalled();

    /// Путь к сокету — нужен диагностике в настройках.
    static QString socketPath();

    void start();
    void stop();
    bool isConnected() const;

    /// Назначить действия на сочетания. Ключ — идентификатор действия
    /// («stop-all», «sound:/data/…»), значение — «ctrl+82».
    ///
    /// Службе уходят только коды клавиш из этого списка: обо всём
    /// остальном, что ты набираешь, она нам не рассказывает.
    void setBindings(const QHash<QString, QString> &bindings);

    /// Попросить службу сообщить следующее нажатие — так пользователь
    /// назначает клавишу, просто нажав её. Ответ придёт сигналом
    /// keyLearned(), а через 10 секунд — learnTimedOut().
    void learnKey();
    void cancelLearn();

    /// Пропускать ли нажатия с цифрового блока, когда Num Lock выключен.
    ///
    /// В играх нампадом управляют — вертолётом в GTA, например, — и там
    /// Num Lock выключают. Без этого каждое движение стреляло бы звуком.
    void setNumpadNeedsNumLock(bool required);

Q_SIGNALS:
    void connected();
    void disconnected();
    void failed(const QString &reason);

    /// Сработало назначенное действие.
    void activated(const QString &actionId);

    void keyLearned(int code, int mods);
    void learnTimedOut();

private Q_SLOTS:
    void onReadyRead();
    void onSocketError();

private:
    void sendWatchList();
    void handleLine(const QString &line);

    QLocalSocket *m_socket = nullptr;
    QTimer       *m_retry  = nullptr;

    /// Действие → сочетание, как задал пользователь.
    QHash<QString, QString> m_bindings;
    /// Код клавиши → список (модификаторы, действие). Одна и та же
    /// клавиша с разными модификаторами — разные действия.
    struct Bound {
        int     mods = 0;
        QString actionId;
    };
    QHash<int, QList<Bound>> m_byCode;

    bool m_ready = false;
    bool m_numpadNeedsNumLock = false;
};

} // namespace sp
