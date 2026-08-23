#pragma once

#include <QWidget>

class QCheckBox;
class QLabel;
class QSlider;
class QToolButton;

namespace sp {

/// Две громкости: что слышит собеседник и что слышишь ты.
///
/// По умолчанию они связаны — это главное, ради чего панель сделана так,
/// а не одним ползунком: пока связка включена, по своей громкости сразу
/// понятно, насколько громко звук уходит в эфир. Разорвать связку можно
/// в один клик, когда нужно приглушить звук себе, не трогая собеседника.
class VolumePanel : public QWidget {
    Q_OBJECT

public:
    explicit VolumePanel(QWidget *parent = nullptr);

    /// Во сколько раз режим недопустимой громкости множит уровень.
    /// Всё, что вылезает за единицу, срезается ограничителем в микшере —
    /// получается грязный перегруз, а не просто «громче».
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

    /// Защита от бесконечного пинг-понга, когда связка тянет второй
    /// ползунок, а тот пытается тянуть первый.
    bool m_updating = false;
};

} // namespace sp
