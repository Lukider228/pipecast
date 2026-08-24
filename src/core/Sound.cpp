#include "core/Sound.h"

#include <QFileInfo>
#include <QJsonArray>

#include <algorithm>

namespace sp {

QJsonObject CuePoint::toJson() const
{
    return QJsonObject{
        {QStringLiteral("name"), name},
        {QStringLiteral("ms"), positionMs},
    };
}

CuePoint CuePoint::fromJson(const QJsonObject &obj)
{
    CuePoint cue;
    cue.name       = obj.value(QStringLiteral("name")).toString();
    cue.positionMs = obj.value(QStringLiteral("ms")).toInteger();
    return cue;
}

Sound::Sound(const QString &filePath)
    : m_path(filePath)
{
    const QFileInfo info(filePath);

    // completeBaseName отрезал бы всё после первой точки, а в именах
    // вроде «Skibidi Or Not.mp3» и «ты слава марлоу？.mp3» точка одна и
    // та же — расширение. Но есть и файлы вообще без расширения
    // («Driving in my car RUS»), поэтому берём baseName только когда
    // расширение действительно есть.
    m_title = info.suffix().isEmpty() ? info.fileName() : info.completeBaseName();
}

void Sound::addCuePoint(const CuePoint &cue)
{
    m_cuePoints.append(cue);

    // Держим точки в порядке следования по треку: так их удобно перебирать
    // и рисовать на вейвформе.
    std::sort(m_cuePoints.begin(), m_cuePoints.end(),
              [](const CuePoint &a, const CuePoint &b) { return a.positionMs < b.positionMs; });
}

void Sound::removeCuePoint(int index)
{
    if (index < 0 || index >= m_cuePoints.size()) {
        return;
    }
    m_cuePoints.removeAt(index);

    if (m_defaultCue == index) {
        m_defaultCue = -1;
    } else if (m_defaultCue > index) {
        --m_defaultCue;
    }
}

void Sound::renameCuePoint(int index, const QString &name)
{
    if (index >= 0 && index < m_cuePoints.size()) {
        m_cuePoints[index].name = name;
    }
}

qint64 Sound::startPositionMs() const
{
    if (m_defaultCue >= 0 && m_defaultCue < m_cuePoints.size()) {
        const qint64 ms = m_cuePoints.at(m_defaultCue).positionMs;
        // Длительность известна и точка в неё не влезает — играем с начала.
        // Иначе движок стартовал бы за концом записи, и нажатие давало бы
        // тишину без всяких объяснений.
        if (m_durationMs > 0 && ms >= m_durationMs) {
            return 0;
        }
        return ms;
    }
    return 0;
}

bool Sound::clampToDuration(qint64 durationMs)
{
    if (durationMs <= 0) {
        return false;
    }

    bool changed = false;
    for (CuePoint &cue : m_cuePoints) {
        if (cue.positionMs > durationMs) {
            cue.positionMs = durationMs;
            changed = true;
        }
    }
    return changed;
}

QJsonObject Sound::toJson() const
{
    QJsonArray cues;
    for (const CuePoint &cue : m_cuePoints) {
        cues.append(cue.toJson());
    }

    QJsonObject obj{
        {QStringLiteral("gain"), m_gain},
        {QStringLiteral("defaultCue"), m_defaultCue},
        {QStringLiteral("cues"), cues},
    };

    // Пишем только то, что пользователь действительно поменял: так файл
    // настроек остаётся читаемым, а переименование звука на диске не
    // тащит за собой мусор.
    if (m_durationMs > 0) {
        obj.insert(QStringLiteral("durationMs"), m_durationMs);
    }
    if (m_order >= 0) {
        obj.insert(QStringLiteral("order"), m_order);
    }
    if (!m_imagePath.isEmpty()) {
        obj.insert(QStringLiteral("image"), m_imagePath);
    }
    if (!m_title.isEmpty()) {
        obj.insert(QStringLiteral("title"), m_title);
    }

    return obj;
}

void Sound::applyJson(const QJsonObject &obj)
{
    if (obj.contains(QStringLiteral("gain"))) {
        m_gain = static_cast<float>(obj.value(QStringLiteral("gain")).toDouble(1.0));
    }
    if (obj.contains(QStringLiteral("title"))) {
        const QString title = obj.value(QStringLiteral("title")).toString();
        if (!title.isEmpty()) {
            m_title = title;
        }
    }

    m_imagePath   = obj.value(QStringLiteral("image")).toString();
    m_defaultCue  = obj.value(QStringLiteral("defaultCue")).toInt(-1);
    m_order       = obj.value(QStringLiteral("order")).toInt(-1);
    m_durationMs  = obj.value(QStringLiteral("durationMs")).toInteger();

    m_cuePoints.clear();
    for (const QJsonValue &value : obj.value(QStringLiteral("cues")).toArray()) {
        m_cuePoints.append(CuePoint::fromJson(value.toObject()));
    }

    if (m_defaultCue >= m_cuePoints.size()) {
        m_defaultCue = -1;
    }
}

} // namespace sp
