#include "ui/Effects.h"

#include "ui/PageStack.h"
#include "ui/Theme.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>
#include <utility>

namespace sp {

// ---------------------------------------------------------------------------
// Blast
// ---------------------------------------------------------------------------

Blast::Blast(QWidget *over)
    : QWidget(over)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_OpaquePaintEvent);
    if (over->isVisible() && Motion::speed() > 0) {
        m_before = pictureOf(over); // a wave that is still on its way included
    }
}

void Blast::start(const QPoint &centre, Kind kind, const QList<QWidget *> &live,
                  const std::function<void()> &atTop)
{
    QWidget *over = parentWidget();
    // One at a time. The one before is in our first picture as far as it has come
    // and has nothing more to do; left where it was, it got into the second one
    // too, and with a few themes tried in a row the window filled up with rings
    // and showed none of them. The title bar now waits for this one.
    for (QWidget *child : over->findChildren<QWidget *>()) {
        auto *before = dynamic_cast<Blast *>(child);
        if (before && before != this) {
            m_hurried = m_hurried || before->isVisible();
            before->m_atTop = {};
            before->hide();
            before->deleteLater();
        } else if (auto *page = dynamic_cast<Dissolve *>(child)) {
            page->hide();
        }
    }
    m_atTop = atTop;
    if (m_before.isNull()) {
        if (m_atTop) {
            m_atTop();
        }
        deleteLater();
        return;
    }
    Motion::settleAll();
    m_after = pictureOf(over);
    m_centre = centre;
    m_kind = kind;
    for (QWidget *widget : live) {
        if (widget && widget->isVisible()) {
            m_live.append(widget);
        }
    }
    for (const QPoint corner : {QPoint(0, 0), QPoint(over->width(), 0), QPoint(0, over->height()),
                                QPoint(over->width(), over->height())}) {
        m_reach = std::max(m_reach, std::hypot(corner.x() - centre.x(), corner.y() - centre.y()));
    }
    const int length = kind == Kind::Explosion ? 1050 : kind == Kind::Collapse ? 420 : 640;
    m_clock = new QVariantAnimation(this);
    m_clock->setDuration(int(length * Motion::speed()));
    m_clock->setStartValue(0.0);
    m_clock->setEndValue(1.0);
    connect(m_clock, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_time = value.toReal();
        const bool there = m_kind == Kind::Collapse ? radius() < m_centre.y() : radius() >= m_centre.y();
        if (m_atTop && there) {
            std::exchange(m_atTop, {})();
        }
        update();
    });
    connect(m_clock, &QVariantAnimation::finished, this, [this] {
        if (m_atTop) {
            std::exchange(m_atTop, {})();
        }
        deleteLater();
    });
    setGeometry(over->rect());
    raise();
    show();
}

void Blast::finish(QWidget *over)
{
    for (QWidget *child : over->findChildren<QWidget *>(Qt::FindDirectChildrenOnly)) {
        if (auto *wave = dynamic_cast<Blast *>(child); wave && wave->isVisible()) {
            if (wave->m_atTop) {
                std::exchange(wave->m_atTop, {})();
            }
            wave->hide();
            wave->deleteLater();
        }
    }
}

void Blast::paintEvent(QPaintEvent *)
{
    if (m_clock->state() == QAbstractAnimation::Stopped && m_time <= 0) {
        // From the first frame that is seen, and not from the moment it was asked
        // for: everything that takes a while lies in between, and the beginning
        // of the wave used to be lost in it.
        QMetaObject::invokeMethod(m_clock, [this] { m_clock->start(); }, Qt::QueuedConnection);
    }
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(rect(), Theme::now().ground);
    switch (m_kind) {
    case Kind::Reveal:    paintReveal(painter); break;
    case Kind::Explosion: paintExplosion(painter); break;
    case Kind::Collapse:  paintCollapse(painter); break;
    }
}

qreal Blast::radius() const
{
    switch (m_kind) {
    case Kind::Reveal:
        // Slowly out of the point that was pressed, quicker across the window. But
        // with one theme chosen right after another there is no time for that, and
        // none of them would be seen before the last.
        return (m_hurried ? 1 - std::pow(1 - m_time, 3) : m_time * m_time * (3 - 2 * m_time)) * (m_reach + 40);
    case Kind::Collapse:
        return std::pow(1 - m_time, 2.2) * m_reach;
    case Kind::Explosion:
        break;
    }
    return (1 - std::pow(1 - std::min(1.0, m_time / 0.55), 2.4)) * (m_reach + 80);
}

void Blast::paintAfter(QPainter &painter, const QPointF &offset)
{
    painter.drawPixmap(offset, m_after);
    for (const QPointer<QWidget> &widget : std::as_const(m_live)) {
        if (widget && widget->isVisible()) {
            painter.drawPixmap(offset + QPointF(widget->mapTo(parentWidget(), QPoint(0, 0))), widget->grab());
        }
    }
}

void Blast::paintReveal(QPainter &painter)
{
    const qreal radius = this->radius();
    painter.drawPixmap(0, 0, m_before);
    QPainterPath inside;
    inside.addEllipse(m_centre, radius, radius);
    painter.save();
    painter.setClipPath(inside);
    paintAfter(painter);
    painter.restore();
    painter.setBrush(Qt::NoBrush);
    for (const auto &[width, alpha] : {std::pair(14.0, 0.18), std::pair(3.0, 0.9)}) {
        painter.setPen(QPen(Theme::faded(Theme::now().accent, alpha * (1 - m_time)), width));
        painter.drawEllipse(m_centre, radius, radius);
    }
}

void Blast::paintCollapse(QPainter &painter)
{
    // What was red falls back into the button.
    const qreal left = radius();
    paintAfter(painter);
    QPainterPath hole;
    hole.addEllipse(m_centre, left, left);
    painter.setClipPath(hole);
    painter.drawPixmap(0, 0, m_before);
}

void Blast::paintExplosion(QPainter &painter)
{
    const qreal wave = std::min(1.0, m_time / 0.55);
    const qreal radius = this->radius();
    const qreal force = 15 * std::pow(1 - m_time, 2.2);
    const QPointF shake(force * std::sin(m_time * 88), force * std::cos(m_time * 71 + 0.7));

    if (wave < 1) {
        painter.drawPixmap(shake, m_before);
    }
    QPainterPath inside;
    inside.addEllipse(m_centre, radius, radius);
    painter.save();
    if (wave < 1) {
        painter.setClipPath(inside);
    }
    paintAfter(painter, shake);
    painter.restore();

    if (wave < 1) {
        // The front of the wave: white hot, then yellow, then red behind it.
        const qreal thick = std::min(radius, 150.0);
        QRadialGradient front(m_centre, std::max(1.0, radius));
        const qreal from = 1 - thick / std::max(1.0, radius);
        const qreal fade = 1 - wave * wave;
        front.setColorAt(std::max(0.0, from), QColor(0xFF, 0x2A, 0x10, 0));
        front.setColorAt(std::max(0.0, from + (1 - from) * 0.45), QColor(0xFF, 0x4A, 0x18, int(150 * fade)));
        front.setColorAt(std::max(0.0, from + (1 - from) * 0.82), QColor(0xFF, 0xD2, 0x3A, int(230 * fade)));
        front.setColorAt(std::max(0.0, from + (1 - from) * 0.96), QColor(0xFF, 0xF8, 0xDC, int(250 * fade)));
        front.setColorAt(1, QColor(0xFF, 0xF8, 0xDC, 0));
        painter.setPen(Qt::NoPen);
        painter.setBrush(front);
        painter.drawEllipse(m_centre, radius, radius);
    }
    // One flash and no more: a flicker can do harm to people who cannot stand it.
    if (m_time < 0.2) {
        painter.fillRect(rect(), QColor(0xFF, 0xEE, 0xB8, int(120 * (1 - m_time / 0.2))));
    }
}

// ---------------------------------------------------------------------------
// Flight
// ---------------------------------------------------------------------------

void Flight::send(QWidget *over, const QPixmap &picture, const QRect &from, const QPoint &to,
                  const std::function<void()> &landed)
{
    if (picture.isNull() || !over->isVisible() || Motion::speed() <= 0) {
        if (landed) {
            landed();
        }
        return;
    }
    auto *flight = new Flight(over);
    flight->setAttribute(Qt::WA_TransparentForMouseEvents);
    flight->m_picture = picture;
    flight->m_from = from;
    flight->m_to = to;
    flight->at(0);
    flight->show();
    flight->raise();
    auto *animation = new QVariantAnimation(flight);
    animation->setDuration(int(420 * Motion::speed()));
    animation->setStartValue(0.0);
    animation->setEndValue(1.0);
    animation->setEasingCurve(QEasingCurve::InOutCubic);
    connect(animation, &QVariantAnimation::valueChanged, flight,
            [flight](const QVariant &value) { flight->at(value.toReal()); });
    connect(animation, &QVariantAnimation::finished, flight, [flight, landed] {
        flight->hide();
        flight->deleteLater();
        if (landed) {
            landed();
        }
    });
    animation->start();
}

void Flight::at(qreal time)
{
    // In a slight arc: along a straight line it looks pushed, not thrown.
    const QPointF start = m_from.center();
    const QPointF bend(0, -40 * std::sin(time * 3.14159));
    const QPointF centre = start + (m_to - start) * time + bend;
    const qreal size = 1 - 0.88 * time;
    QRectF where(0, 0, m_from.width() * size, m_from.height() * size);
    where.moveCenter(centre);
    m_opacity = 1 - 0.55 * time;
    setGeometry(where.toAlignedRect());
    update();
}

void Flight::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.setOpacity(m_opacity);
    painter.drawPixmap(rect(), m_picture);
}

} // namespace sp
