#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>

namespace sp {

/// Именованная точка старта на таймлайне.
///
/// Смысл в том, чтобы не отматывать каждый раз вручную: у длинного трека
/// можно один раз отметить «припев», «дроп», «вступление» — и дальше
/// запускать сразу оттуда.
struct CuePoint {
    QString name;
    qint64  positionMs = 0;

    QJsonObject toJson() const;
    static CuePoint fromJson(const QJsonObject &obj);
};

/// Один звук в библиотеке.
class Sound {
public:
    Sound() = default;
    explicit Sound(const QString &filePath);

    const QString &path() const { return m_path; }
    const QString &title() const { return m_title; }
    const QString &category() const { return m_category; }

    void setTitle(const QString &title) { m_title = title; }
    void setCategory(const QString &category) { m_category = category; }

    /// Длительность известна только после первого декодирования; до этого
    /// ноль, и интерфейс просто не показывает время.
    qint64 durationMs() const { return m_durationMs; }
    void setDurationMs(qint64 ms) { m_durationMs = ms; }

    /// Своя картинка для плитки. Пустой путь — картинки нет, тогда в
    /// квадратном виде рисуется первая буква названия.
    const QString &imagePath() const { return m_imagePath; }
    void setImagePath(const QString &path) { m_imagePath = path; }

    /// Персональная громкость звука, 0.0…2.0. Нужна, чтобы подтянуть
    /// тихие записи до остальных, не трогая общий уровень.
    float gain() const { return m_gain; }
    void setGain(float gain) { m_gain = gain; }

    const QList<CuePoint> &cuePoints() const { return m_cuePoints; }
    void addCuePoint(const CuePoint &cue);
    void removeCuePoint(int index);
    void renameCuePoint(int index, const QString &name);

    /// С какой точки запускать по умолчанию: −1 — с начала, иначе индекс
    /// в cuePoints(). Именно это избавляет от ручной перемотки.
    int defaultCue() const { return m_defaultCue; }
    void setDefaultCue(int index) { m_defaultCue = index; }

    /// Позиция старта в миллисекундах с учётом точки по умолчанию.
    /// Никогда не выходит за пределы записи: точка за концом файла означает
    /// старт с начала, а не тишину.
    qint64 startPositionMs() const;

    /// Подтянуть метки под фактическую длину записи. Нужно, когда файл
    /// заменили другим под тем же именем: метки остаются от прежнего и
    /// могут указывать за конец нового.
    /// Возвращает true, если что-то подвинулось — тогда настройки надо
    /// сохранить.
    bool clampToDuration(qint64 durationMs);

    /// Место звука в списке своей категории, выставленное перетаскиванием.
    /// −1 — порядок не задан, такие звуки идут после расставленных вручную,
    /// по алфавиту.
    int order() const { return m_order; }
    void setOrder(int order) { m_order = order; }

    /// Сохраняются только настройки пользователя — сам файл на диске
    /// остаётся источником правды для всего остального.
    QJsonObject toJson() const;
    void applyJson(const QJsonObject &obj);

private:
    QString m_path;
    QString m_title;
    QString m_category;

    qint64 m_durationMs = 0;
    float  m_gain       = 1.0f;
    QString m_imagePath;

    QList<CuePoint> m_cuePoints;
    int             m_defaultCue = -1;
    int             m_order      = -1;

};

} // namespace sp
