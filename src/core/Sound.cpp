#include "core/Sound.h"

#include <QFileInfo>
#include <QJsonArray>

#include <algorithm>
#include <utility>
#include <vector>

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

    // completeBaseName would cut off everything after the first dot, and
    // in names like "Skibidi Or Not.mp3" that dot is the extension. But
    // there are also files with no extension at all ("Driving in my car
    // RUS"), so we take baseName only when there really is one.
    m_title = info.suffix().isEmpty() ? info.fileName() : info.completeBaseName();
}

void Sound::addCuePoint(const CuePoint &cue)
{
    m_cuePoints.append(cue);
    sortCuePoints();
}

void Sound::moveCuePoint(int index, qint64 positionMs)
{
    if (index >= 0 && index < m_cuePoints.size()) {
        m_cuePoints[index].positionMs = std::max<qint64>(0, positionMs);
    }
}

void Sound::sortCuePoints()
{
    // Kept in the order they occur in the track: that way they are convenient
    // to step through and to draw on the waveform. The default start is an
    // index into the list, so it has to follow its point: a new mark placed
    // before it used to take its place, and the sound silently began from
    // somewhere else.
    const bool hasDefault = m_defaultCue >= 0 && m_defaultCue < m_cuePoints.size();
    std::vector<std::pair<CuePoint, bool>> points;
    for (int i = 0; i < m_cuePoints.size(); ++i) {
        points.emplace_back(m_cuePoints.at(i), hasDefault && i == m_defaultCue);
    }
    std::stable_sort(points.begin(), points.end(), [](const auto &a, const auto &b) {
        return a.first.positionMs < b.first.positionMs;
    });
    for (int i = 0; i < m_cuePoints.size(); ++i) {
        m_cuePoints[i] = points[size_t(i)].first;
        if (points[size_t(i)].second) {
            m_defaultCue = i;
        }
    }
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
        // The duration is known and the point does not fit inside it — so
        // play from the start. Otherwise the engine would begin past the
        // end of the recording, and a press would give silence with no
        // explanation at all.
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

    // Write only what the user actually changed: that keeps the settings
    // file readable, and renaming a sound on disk does not drag a trail of
    // rubbish along with it.
    if (m_durationMs > 0) {
        obj.insert(QStringLiteral("durationMs"), m_durationMs);
    }
    if (m_order >= 0) {
        obj.insert(QStringLiteral("order"), m_order);
    }
    if (!m_imagePath.isEmpty()) {
        obj.insert(QStringLiteral("image"), m_imagePath);
    }
    if (!m_showsOwnImage) {
        obj.insert(QStringLiteral("noImage"), true);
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
    m_showsOwnImage = !obj.value(QStringLiteral("noImage")).toBool();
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
