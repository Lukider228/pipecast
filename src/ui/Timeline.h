#pragma once

#include "audio/AudioData.h"
#include "core/Sound.h"
#include "ui/Motion.h"

#include <QPixmap>
#include <QWidget>

#include <optional>
#include <vector>

namespace sp {

/// The recording across the whole width of the window: where it is loud, where
/// there is almost nothing, and where it is now.
///
///   • press or drag on the wave   — play from there
///   • press under the wave        — put a mark
///   • right button on the wave    — put a mark
///   • press a mark                — play from it
///   • drag a mark                 — move it
///   • right button on a mark      — name it, start from it, take it away
///
/// The height is the real one: a recording twice as quiet is drawn twice as
/// low. A wave stretched to fill the strip would make every sound look equally
/// loud, and telling them apart is what it is there for.
class Timeline : public QWidget {
    Q_OBJECT

public:
    explicit Timeline(QWidget *parent = nullptr);

    static constexpr int kHeight = 84;

    /// A library sound, with its marks. A copy is kept: the library throws all
    /// its sounds away at every rescan, and a pointer into it once made the
    /// next repaint read freed memory.
    void setSound(const Sound &sound, const AudioDataPtr &data, const QColor &color);
    /// Something without marks: a phrase, a catalog preview.
    void setRecording(const QString &id, const AudioDataPtr &data, const QColor &color);
    void clear();
    /// The same sound, whose marks have changed.
    void updateSound(const Sound &sound);
    void setWaveColor(const QColor &color);

    /// Negative: not playing.
    void setPosition(qint64 ms);
    /// Where the other copies of it are, when it is played on top of itself.
    void setEchoes(const QList<qint64> &positions);
    /// Heard only here, not by the others.
    void setPrivate(bool on);

    qint64 durationMs() const;
    QSize sizeHint() const override { return {600, kHeight}; }

Q_SIGNALS:
    /// The wave is being dragged across. `finished`: the button was let go.
    /// Until then a sound that is playing should follow, and one that is not
    /// should wait: it starts once, not at every twitch of the mouse.
    void scrubbed(qint64 positionMs, bool finished);
    void markActivated(int index);
    void markAdded(qint64 positionMs);
    void markMoved(int index, qint64 positionMs);
    void markMenuRequested(int index, const QPoint &globalPos);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    static constexpr int kLane = 18;

    int    waveHeight() const { return height() - kLane; }
    void   show(const QString &id, const AudioDataPtr &data, const QColor &color);
    bool   isLoading() const { return m_data && !m_data->isComplete(); }
    /// The outline of the whole recording, one value per device pixel.
    void   measure();
    const QPixmap &wave(bool played);
    qreal  xFor(qint64 ms) const;
    qint64 msAt(qreal x) const;
    int    markAt(const QPoint &point) const;
    QRect  labelRect(int index) const;
    void   refreshWhileLoading();

    std::optional<Sound> m_sound;
    QString      m_id;
    AudioDataPtr m_data;
    QColor       m_color;
    bool         m_private = false;

    std::vector<float> m_shape;
    size_t       m_measured = 0; ///< how many peaks the outline was made from
    QPixmap      m_rest;
    QPixmap      m_done;

    qint64 m_position = -1;
    QList<qint64> m_echoes;
    qreal  m_hoverX = -1;
    int    m_hoverMark = -1;
    bool   m_scrubbing = false;
    int    m_heldMark = -1;
    qreal  m_heldFrom = 0;
    bool   m_markMoved = false;

    Motion m_grow{this, 240};
    Motion m_hover{this, 110};
    Motion m_live{this, 160};
};

} // namespace sp
