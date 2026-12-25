#pragma once

#include "ui/Motion.h"

#include <QPixmap>
#include <QWidget>

namespace sp {

class Button;

/// What the window does while everything is six times louder.
///
/// The button used to turn red, and that was all: a mode that deafens a whole
/// conversation looked like any other switch. Now the theme gives way to a red
/// one, see Theme::setNuclear(), and these three do the rest.

/// The tape across the top: what is going on, and the way out of it.
class HazardTape : public QWidget {
    Q_OBJECT
public:
    explicit HazardTape(QWidget *parent = nullptr);
    static constexpr int kHeight = 40;

    /// The stripes move while something is heard, and only then: this is called
    /// from the playback, there is no timer of its own.
    void advance(qreal level);

Q_SIGNALS:
    void offRequested();

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    Button *m_off = nullptr;
    qreal   m_phase = 0;
};

/// The edges of the window, burning as loud as it is.
class Glow : public QWidget {
public:
    enum class Edge { Left, Right };
    Glow(Edge edge, QWidget *over);
    void setLevel(qreal level);
    /// At once. Nobody will come with another level any more, and what is left
    /// to die down slowly would burn for ever.
    void putOut();

protected:
    void paintEvent(QPaintEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void place();
    Edge  m_edge;
    qreal m_level = 0;
};

/// The switching over: the red spreads from the button as a wave of an
/// explosion and shakes the window. Back again it falls in on itself, quicker
/// and without the noise.
///
/// Two pictures, before and after, are moved about over the live window: it is
/// drawn twice in all and not at every frame. Without animations in the system
/// nothing of this is shown.
class Blast : public QWidget {
public:
    /// Take the picture now, change everything, then start().
    explicit Blast(QWidget *over);
    void start(const QPoint &centre, bool on);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QPixmap m_before;
    QPixmap m_after;
    QPointF m_centre;
    qreal   m_reach = 0;
    qreal   m_time = 0;
    bool    m_on = true;
};

} // namespace sp
