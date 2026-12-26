#pragma once

#include "ui/Motion.h"

#include <QList>
#include <QPixmap>
#include <QPointer>
#include <QWidget>

#include <functional>

namespace sp {

/// One look of the window giving way to another, from the place that was
/// pressed.
///
/// Two pictures, before and after, are moved about over the live window: it is
/// drawn twice in all and not at every frame. What moves by itself, an
/// equaliser or the playhead, is drawn anew all the same, or it would stand
/// still for as long as the wave takes and then jump. Without animations in the
/// system nothing of this is shown.
class Blast : public QWidget {
public:
    enum class Kind {
        Reveal,    ///< another theme spreads over the window
        Explosion, ///< the overdrive: a wave of fire, and the window shakes
        Collapse,  ///< back from it: the fire falls in on itself
    };

    /// Take the picture now, change everything, then start().
    explicit Blast(QWidget *over);
    /// `live`: what goes on moving under it. `atTop` is called when the wave
    /// comes to the upper edge: the title bar above it is not ours to draw, but
    /// it can be told when to change.
    void start(const QPoint &centre, Kind kind, const QList<QWidget *> &live = {},
               const std::function<void()> &atTop = {});
    /// Whatever wave is passing over this has been and gone.
    static void finish(QWidget *over);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    qreal radius() const;
    void paintAfter(QPainter &painter, const QPointF &offset = {});
    void paintReveal(QPainter &painter);
    void paintExplosion(QPainter &painter);
    void paintCollapse(QPainter &painter);

    QPixmap m_before;
    QPixmap m_after;
    QList<QPointer<QWidget>> m_live;
    std::function<void()>    m_atTop;
    QVariantAnimation       *m_clock = nullptr;
    QPointF m_centre;
    qreal   m_reach = 0;
    qreal   m_time = 0;
    Kind    m_kind = Kind::Reveal;
    bool    m_hurried = false; ///< it has cut another one short
};

/// A thing that has been put somewhere else, on its way there. It shrinks as it
/// goes, and one sees where it has landed instead of being told.
class Flight : public QWidget {
public:
    /// From this place of `over` to that point of it. `landed` is called at the
    /// end, or at once if there is nothing to show.
    static void send(QWidget *over, const QPixmap &picture, const QRect &from, const QPoint &to,
                     const std::function<void()> &landed = {});

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    using QWidget::QWidget;
    void at(qreal time);

    QPixmap m_picture;
    QRectF  m_from;
    QPointF m_to;
    qreal   m_opacity = 1;
};

} // namespace sp
