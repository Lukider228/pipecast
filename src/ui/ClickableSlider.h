#pragma once

#include <QMouseEvent>
#include <QSlider>
#include <QStyle>
#include <QStyleOptionSlider>

namespace sp {

/// A slider you can grab anywhere along the groove.
///
/// A plain QSlider clicked next to the handle jumps by one page — to drag
/// it you have to hit the little circle exactly. On a thin groove that is
/// infuriating: you aim for the handle, and it hops by a fixed step and
/// lands somewhere else entirely.
///
/// Here a click anywhere sets the value under the cursor right away, and
/// the handle ends up under it — so the normal dragging takes over from
/// there. The class has no signals or slots of its own, so it needs no
/// Q_OBJECT: with the macro, a header-only class would need a separate moc
/// pass.
class ClickableSlider : public QSlider {
public:
    using QSlider::QSlider;

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && orientation() == Qt::Horizontal) {
            QStyleOptionSlider option;
            initStyleOption(&option);

            const QRect handle =
                style()->subControlRect(QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, this);

            const QPoint position = event->position().toPoint();

            // If the handle itself was hit, change nothing — otherwise the
            // value would twitch at the moment you grabbed it.
            if (!handle.contains(position)) {
                const int span = width() - handle.width();
                const int value = QStyle::sliderValueFromPosition(
                    minimum(), maximum(), position.x() - handle.width() / 2, span,
                    option.upsideDown);
                setValue(value);
            }
        }

        // The base handler always runs: after setValue the handle is
        // already under the cursor, and it honestly starts a drag.
        QSlider::mousePressEvent(event);
    }
};

} // namespace sp
