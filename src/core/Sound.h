#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>

namespace sp {

/// A named start point on the timeline.
///
/// The point is to avoid scrubbing by hand every time: in a long track you
/// can mark "chorus", "drop", "intro" once — and from then on start
/// straight from there.
struct CuePoint {
    QString name;
    qint64  positionMs = 0;

    QJsonObject toJson() const;
    static CuePoint fromJson(const QJsonObject &obj);
};

/// One sound in the library.
class Sound {
public:
    Sound() = default;
    explicit Sound(const QString &filePath);

    const QString &path() const { return m_path; }
    const QString &title() const { return m_title; }
    const QString &category() const { return m_category; }

    void setTitle(const QString &title) { m_title = title; }
    void setCategory(const QString &category) { m_category = category; }

    /// The duration is only known after the first decode; zero until then,
    /// and the interface simply shows no time.
    qint64 durationMs() const { return m_durationMs; }
    void setDurationMs(qint64 ms) { m_durationMs = ms; }

    /// A picture chosen by hand. An empty path means that none has been: then the
    /// one that lies in the file itself is shown, if it has one and if that has
    /// not been taken away.
    const QString &imagePath() const { return m_imagePath; }
    void setImagePath(const QString &path) { m_imagePath = path; }
    bool showsOwnImage() const { return m_showsOwnImage; }
    void setShowsOwnImage(bool shows) { m_showsOwnImage = shows; }

    /// The sound's own volume, 0.0…2.0. It is there to pull quiet
    /// recordings up to the level of the rest without touching the overall
    /// volume.
    float gain() const { return m_gain; }
    void setGain(float gain) { m_gain = gain; }

    const QList<CuePoint> &cuePoints() const { return m_cuePoints; }
    void addCuePoint(const CuePoint &cue);
    void removeCuePoint(int index);
    void renameCuePoint(int index, const QString &name);
    /// Moves a point along the track and nothing else: the list stays in the
    /// order it was in, so that an index held while dragging stays true.
    /// sortCuePoints() puts them back in order when the drag is over.
    void moveCuePoint(int index, qint64 positionMs);
    void sortCuePoints();

    /// Where to start by default: −1 means from the beginning, otherwise
    /// an index into cuePoints(). This is exactly what saves the manual
    /// scrubbing.
    int defaultCue() const { return m_defaultCue; }
    void setDefaultCue(int index) { m_defaultCue = index; }

    /// The start position in milliseconds, taking the default cue into
    /// account. Never runs off the end of the recording: a point past the
    /// end of the file means start from the beginning, not silence.
    qint64 startPositionMs() const;

    /// Pull the cue points back inside the actual length of the recording.
    /// Needed when the file has been replaced by another one under the
    /// same name: the points are left over from the previous one and may
    /// sit past the end of the new one.
    /// Returns true if anything moved — the settings then have to be saved.
    bool clampToDuration(qint64 durationMs);

    /// The sound's place in its category, set by dragging. −1 means no
    /// order was given; those sounds come after the hand-arranged ones, in
    /// alphabetical order.
    int order() const { return m_order; }
    void setOrder(int order) { m_order = order; }

    /// Only the user's settings are saved — the file on disk stays the
    /// source of truth for everything else.
    QJsonObject toJson() const;
    void applyJson(const QJsonObject &obj);

private:
    QString m_path;
    QString m_title;
    QString m_category;

    qint64 m_durationMs = 0;
    float  m_gain       = 1.0f;
    QString m_imagePath;
    bool    m_showsOwnImage = true;

    QList<CuePoint> m_cuePoints;
    int             m_defaultCue = -1;
    int             m_order      = -1;

};

} // namespace sp
