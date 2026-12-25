#pragma once

#include <QEasingCurve>
#include <QVariantAnimation>
#include <QWidget>

namespace sp {

/// One animated number of a widget: how far it is hovered, pressed, switched.
///
/// Runs only on its way from one value to another and then goes quiet, so an
/// idle window costs nothing. A widget nobody can see jumps straight to the
/// end: there is no one to show the movement to.
class Motion {
public:
    explicit Motion(QWidget *host, int durationMs = 130,
                    QEasingCurve::Type curve = QEasingCurve::OutCubic)
        : m_host(host), m_duration(durationMs)
    {
        m_animation.setEasingCurve(curve);
        QObject::connect(&m_animation, &QVariantAnimation::valueChanged, host,
                         [this](const QVariant &value) {
            m_value = value.toReal();
            m_host->update();
        });
    }

    qreal value() const { return m_value; }
    qreal target() const { return m_target; }
    bool  isMoving() const { return m_animation.state() == QAbstractAnimation::Running; }

    void to(qreal target, int durationMs = -1)
    {
        if (qFuzzyCompare(m_target + 1, target + 1)) {
            return;
        }
        m_target = target;
        m_animation.stop();
        const int duration = int((durationMs < 0 ? m_duration : durationMs) * speed());
        if (duration <= 0 || !m_host->isVisible()) {
            jump(target);
            return;
        }
        m_animation.setDuration(duration);
        m_animation.setStartValue(m_value);
        m_animation.setEndValue(target);
        m_animation.start();
    }

    void jump(qreal value)
    {
        m_animation.stop();
        m_value = m_target = value;
        m_host->update();
    }

    /// The desktop's animation speed: 0 means "no animations", and that is a
    /// person's decision for the whole system rather than for one program.
    static qreal speed();

private:
    QWidget          *m_host;
    QVariantAnimation m_animation;
    int               m_duration;
    qreal             m_value = 0;
    qreal             m_target = 0;
};

} // namespace sp
