#pragma once

#include <KSharedConfig>

#include <QHash>
#include <QObject>
#include <QString>

namespace sp {

/// Настройки приложения. Лежат в ~/.config/pipecastrc и пишутся сразу,
/// чтобы падение или убийство процесса не съело только что выставленную
/// громкость.
class Settings : public QObject {
    Q_OBJECT

public:
    explicit Settings(QObject *parent = nullptr);

    QString soundFolder() const;
    void setSoundFolder(const QString &path);

    /// Громкость того, что слышит собеседник (0.0…2.0).
    float micVolume() const;
    void setMicVolume(float value);

    /// Громкость того, что слышишь ты сам (0.0…2.0).
    float monitorVolume() const;
    void setMonitorVolume(float value);

    /// Связаны ли ползунки. По умолчанию да — чтобы по своей громкости
    /// было понятно, насколько громко звук уходит собеседнику. Развязать
    /// можно, когда нужно приглушить звук себе, не трогая эфир.
    bool volumesLinked() const;
    void setVolumesLinked(bool linked);

    /// Сколько памяти отдаём под декодированные звуки, в мегабайтах.
    int memoryBudgetMb() const;
    void setMemoryBudgetMb(int mb);

    /// Проигрывать ли звук себе в наушники (независимо от микрофона).
    bool monitorEnabled() const;
    void setMonitorEnabled(bool enabled);

    /// Останавливать ли предыдущий звук при запуске нового.
    bool singleSoundMode() const;
    void setSingleSoundMode(bool enabled);

    /// Вкладка категории, открытая в прошлый раз. Пустая строка — «Все».
    /// Отсутствие записи означает «ещё не выбирали» — тогда открывается
    /// основная папка, а не «Все».
    QString lastCategory() const;
    bool hasLastCategory() const;
    void setLastCategory(const QString &category);

    /// Порядок вкладок категорий, расставленный вручную.
    QStringList categoryOrder() const;
    void setCategoryOrder(const QStringList &order);

    /// Размер и положение окна, чтобы оно открывалось там же, где закрыли.
    QByteArray windowGeometry() const;
    void setWindowGeometry(const QByteArray &geometry);

    /// Уровень эфира в процентах. Свой, а не системный: PipeWire
    /// применяет громкость приложения на входе приёмника, а мы берём
    /// сигнал с выхода — то есть до регулятора. Повторить «как в
    /// колонках» этим способом нельзя, поэтому уровень задаётся здесь.
    int broadcastLevel() const;
    void setBroadcastLevel(int percent);

    /// Скорость синтеза речи, слов в минуту. Умолчание espeak — 175,
    /// и на русском это неразборчивая скороговорка.
    int speechRate() const;
    void setSpeechRate(int wordsPerMinute);

    /// Была ли открыта строка синтеза. Открывать её заново при каждом
    /// запуске — лишнее движение для того, кто ей пользуется постоянно.
    bool speechBarOpen() const;
    void setSpeechBarOpen(bool open);

    /// Выбранный голос синтеза.
    QString speechVoice() const;
    void setSpeechVoice(const QString &id);

    /// Последние произнесённые фразы. Нужны, чтобы повторять их
    /// стрелкой вверх, как в командной строке.
    QStringList speechHistory() const;
    void setSpeechHistory(const QStringList &phrases);

    /// Приложения, которым разрешён эфир ретранслятора.
    ///
    /// Именно разрешённые, а не запрещённые. Новая программа не попадает
    /// в эфир, пока её не включат руками: список запрещённых означал бы,
    /// что любое только что запущенное приложение начинает вещать без
    /// ведома хозяина — а через микрофон это уходит собеседникам.
    QStringList broadcastAllowed() const;
    void setBroadcastAllowed(const QStringList &apps);

    /// Режим недопустимой громкости. Не сохраняется между запусками
    /// намеренно: включённым его забывают, а обнаруживают уже в разговоре.
    bool nuclearMode() const { return m_nuclear; }
    void setNuclearMode(bool on) { m_nuclear = on; }

    /// Не давать клавишам цифрового блока срабатывать при выключенном
    /// Num Lock. В играх нампадом управляют, и там Num Lock выключен —
    /// без этого каждое движение стреляло бы звуком.
    ///
    /// По умолчанию ВЫКЛЮЧЕНО, и это осознанный выбор. Состояние берётся
    /// с лампочки клавиатуры, а она умеет расходиться с раскладкой: на
    /// Wayland цифры или стрелки решает композитор, лампочка живёт своей
    /// жизнью. При расхождении клавиши молчат без всякой видимой причины
    /// — худший вид поломки. Пусть лучше включает тот, кому это нужно.
    bool numpadNeedsNumLock() const;
    void setNumpadNeedsNumLock(bool required);

    /// Громкость прослушивания в каталоге, 0…150 %. Отдельная от
    /// остальных: там звуки слушают мельком и подряд, а мемные записи
    /// сведены до предела и по умолчанию бьют по ушам.
    int catalogVolume() const;
    void setCatalogVolume(int percent);

    /// Вид плиток: «rows» — строки во всю ширину, «squares» — квадраты
    /// с картинками. Незнакомое значение откатывается к строкам.
    QString tileStyle() const;
    void setTileStyle(const QString &style);

    /// Цветовая схема, идентификатор из Theme::schemes(). Незнакомое
    /// значение молча вернётся к умолчанию.
    QString colorScheme() const;
    void setColorScheme(const QString &id);

    /// Язык интерфейса: «en», «ru» или пустая строка — «как в системе».
    /// Пустая по умолчанию: программа должна открываться на языке
    /// системы, а не спрашивать об этом при первом запуске.
    QString language() const;
    void setLanguage(const QString &code);

    /// Действие → сочетание, например «stop-all» → «82», «play-selected»
    /// → «ctrl+82». Формат разбирается parseCombo() из input/KeyNames.h.
    QHash<QString, QString> hotkeyBindings() const;
    void setHotkeyBindings(const QHash<QString, QString> &bindings);

Q_SIGNALS:
    void volumesChanged();
    void soundFolderChanged();

private:
    KSharedConfig::Ptr m_config;
    bool               m_nuclear = false;
};

} // namespace sp
