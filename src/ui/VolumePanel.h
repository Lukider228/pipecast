#pragma once

#include <QWidget>

class QCheckBox;
class QLabel;
class QSlider;
class QToolButton;

namespace sp {

/// Two volumes: what the person on the other end hears, and what you
/// hear.
///
/// By default they are linked — that is the main reason the panel is built
/// this way instead of as a single slider: while the link is on, your own
/// volume tells you straight away how loud the sound is going out on the
/// air. The link can be broken in one click when you want to quieten
/// things for yourself without touching the other end.
class VolumePanel : public QWidget {
    Q_OBJECT

public:
    explicit VolumePanel(QWidget *parent = nullptr);

    /// How much the outrageous-volume mode multiplies the level by.
    /// Everything past unity is clipped by the limiter in the mixer — what
    /// comes out is dirty overdrive, not simply "louder".
    static constexpr float kNuclearGain = 6.0f;

    float micVolume() const;
    float monitorVolume() const;
    bool isLinked() const;
    bool isMonitorEnabled() const;
    bool isNuclear() const;

    void setNuclear(bool on);

    void setMicVolume(float value);
    void setMonitorVolume(float value);
    void setLinked(bool linked);
    void setMonitorEnabled(bool enabled);

Q_SIGNALS:
    void micVolumeChanged(float value);
    void monitorVolumeChanged(float value);
    void linkedChanged(bool linked);
    void monitorEnabledChanged(bool enabled);
    void nuclearChanged(bool on);

private:
    void updateLabels();
    void applyNuclearLook(bool on);

    QSlider     *m_micSlider     = nullptr;
    QSlider     *m_monitorSlider = nullptr;
    QLabel      *m_micLabel      = nullptr;
    QLabel      *m_monitorLabel  = nullptr;
    QToolButton *m_linkButton    = nullptr;
    QCheckBox   *m_monitorToggle = nullptr;
    QToolButton *m_nuclearButton = nullptr;

    /// Guards against endless ping-pong, where the link drags the second
    /// slider and that one tries to drag the first back.
    bool m_updating = false;
};

} // namespace sp
