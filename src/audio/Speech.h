#pragma once

#include <QObject>
#include <QString>

class QProcess;

namespace sp {

/// Синтез речи через внешний движок.
///
/// Движок не зашит: класс сам находит лучший из установленных. Так
/// человек может улучшить качество голоса, ничего не пересобирая —
/// поставил RHVoice, и следующий запуск говорит им.
///
/// Результат — обычный WAV во временном файле. Дальше он проходит через
/// тот же декодер и тот же движок воспроизведения, что и звуки: значит
/// работают и раздельные громкости, и прослушивание себе, и красная
/// кнопка, и ничего для этого не пришлось писать заново.
class Speech : public QObject {
    Q_OBJECT

public:
    explicit Speech(QObject *parent = nullptr);
    ~Speech() override;

    /// Есть ли в системе хоть какой-то движок.
    bool isAvailable() const { return !m_engine.isEmpty(); }

    /// Название найденного движка — показывается в интерфейсе, чтобы было
    /// понятно, чей голос звучит и что можно улучшить.
    QString engineName() const { return m_engineName; }

    /// Готовый голос: движок плюс набор параметров под характер.
    struct Voice {
        QString id;        ///< ключ для настроек
        QString label;     ///< что видно в списке
        QString engine;    ///< "espeak" или "rhvoice"
        QString variant;   ///< вариант голоса espeak или профиль RHVoice
        int     pitch = 50;
        int     rateShift = 0; ///< поправка к общей скорости, слов/мин
        /// Выравнивание громкости. Движки выдают заметно разный уровень,
        /// и без поправки переключение голоса меняло бы громкость в эфире.
        float   gain = 1.0f;
    };

    /// Голоса, доступные прямо сейчас. Первым идёт тот, что выбран.
    QList<Voice> voices() const;

    void setVoice(const QString &id);
    QString currentVoiceId() const { return m_voiceId; }

    /// Поправка громкости выбранного голоса.
    float currentVoiceGain() const;

    /// Совет по установке голоса получше, если стоит только запасной.
    QString upgradeHint() const;

    /// Синтезировать фразу. Результат придёт сигналом ready().
    void say(const QString &text);

    /// Прервать синтез, если он ещё идёт.
    void cancel();

    /// Скорость речи в словах в минуту.
    void setRate(int wordsPerMinute) { m_rate = wordsPerMinute; }

Q_SIGNALS:
    /// Путь к готовому WAV. Файл временный, удаляется при следующем вызове.
    void ready(const QString &wavPath);
    void failed(const QString &reason);

private:
    void detectEngine();
    static bool hasRHVoiceVoices();

    QProcess *m_process = nullptr;
    QString   m_engine;      ///< путь к исполняемому файлу
    QString   m_engineName;  ///< человеческое имя
    QString   m_outputPath;
    /// RHVoice есть, но голосов нет — говорим об этом отдельно,
    /// иначе человек видит рабочий движок, который молчит.
    bool      m_rhvoiceWithoutVoices = false;
    int       m_rate = 135;
    QString   m_voiceId;
    QList<Voice> m_voices;
    void buildVoiceList();
};

} // namespace sp
