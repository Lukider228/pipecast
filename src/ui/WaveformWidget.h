#pragma once

#include "audio/AudioData.h"
#include "core/Sound.h"

#include <QWidget>

#include <optional>

namespace sp {

/// A waveform with seeking and cue points.
///
/// The cue points are the main reason this widget exists at all: mark a
/// spot in the track once, give it a name, and from then on start straight
/// from there instead of scrubbing by hand every time.
///
///   • click on the wave      — seek
///   • click on a cue's flag  — play from it
///   • right button           — add a point, make it the default start,
///                              rename it, delete it
class WaveformWidget : public QWidget {
    Q_OBJECT

public:
    explicit WaveformWidget(QWidget *parent = nullptr);

    /// Which sound is being shown.
    ///
    /// The widget keeps a copy. It used to keep the pointer, and the library
    /// throws all its sounds away on every rescan: a file copied into the
    /// folder was enough for the next repaint to read freed memory.
    void setSound(const Sound *sound);
    void setAudioData(const AudioDataPtr &data);

    /// The current playback position in frames; −1 means nothing is
    /// playing.
    void setPlayPosition(qint64 frames);

    /// The strip is deliberately short and of fixed height. It used to
    /// sit in a stretchable splitter and ate a third of the window — while
    /// people only glance at it and do their work in the list.
    QSize sizeHint() const override { return {600, kPreferredHeight}; }
    QSize minimumSizeHint() const override { return {200, kPreferredHeight}; }

    static constexpr int kPreferredHeight = 72;

Q_SIGNALS:
    /// The user is dragging across the wave with the button held down.
    ///
    /// `finished` means the button was released. While it is false, a
    /// sound that is already playing should be sought, and a stopped one
    /// left alone: it starts once on release rather than on every twitch
    /// of the mouse.
    void scrubbed(qint64 positionMs, bool finished);
    /// The user poked a cue's flag — play from it.
    void cueActivated(int cueIndex);

    /// Changes to the cue points. The owner (MainWindow) saves them.
    void cueAddRequested(qint64 positionMs);
    void cueRemoveRequested(int cueIndex);
    void cueRenameRequested(int cueIndex);
    void cueSetDefaultRequested(int cueIndex);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    /// The index of the cue point whose flag is under the cursor, else −1.
    int cueAtPosition(const QPoint &point) const;
    qint64 msAtX(int x) const;
    int xForMs(qint64 ms) const;
    qint64 totalMs() const;

    QRect waveRect() const;
    QRect rulerRect() const;

    std::optional<Sound> m_sound;
    AudioDataPtr m_data;

    qint64 m_playFrames = -1;
    int    m_hoverCue   = -1;
    int    m_hoverX     = -1;

    /// Whether a drag across the wave is under way. While it is, the
    /// cursor is drawn at the mouse rather than at the real playback
    /// position — otherwise it would jitter between where the drag is
    /// going and where the engine has managed to seek to.
    bool   m_scrubbing  = false;
    qint64 m_scrubMs    = 0;
};

} // namespace sp
