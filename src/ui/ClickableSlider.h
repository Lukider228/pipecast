#pragma once

#include <QMouseEvent>
#include <QSlider>
#include <QStyle>
#include <QStyleOptionSlider>

namespace sp {

/// Ползунок, который подхватывается в любой точке дорожки.
///
/// Обычный QSlider по клику мимо ручки делает шаг на страницу — чтобы
/// утащить его, надо попасть точно в кружок. На тонкой дорожке это
/// раздражает: целишься в ползунок, а он прыгает на фиксированный шаг
/// и уезжает не туда.
///
/// Здесь клик в любом месте сразу ставит значение под курсор, а ручка
/// оказывается под ним — поэтому дальше работает штатное перетаскивание.
/// Своих сигналов и слотов у класса нет, поэтому Q_OBJECT ему не нужен:
/// с макросом header-only класс потребовал бы отдельного прогона moc.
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

            // Если попали по самой ручке, ничего не меняем — иначе
            // значение дёрнулось бы в момент захвата.
            if (!handle.contains(position)) {
                const int span = width() - handle.width();
                const int value = QStyle::sliderValueFromPosition(
                    minimum(), maximum(), position.x() - handle.width() / 2, span,
                    option.upsideDown);
                setValue(value);
            }
        }

        // Базовый обработчик вызывается всегда: после setValue ручка уже
        // под курсором, и он честно начинает перетаскивание.
        QSlider::mousePressEvent(event);
    }
};

} // namespace sp
