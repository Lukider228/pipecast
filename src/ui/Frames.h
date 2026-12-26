#pragma once

#include <QAbstractAnimation>
#include <QElapsedTimer>
#include <QPointer>
#include <QTimer>
#include <QWidget>
#include <QWindow>

#include <functional>
#include <vector>

namespace sp {

/// The pace of everything that moves: one step for every frame of the monitor.
///
/// Left to itself Qt moves things sixty times a second whatever the monitor
/// does. On one that shows a hundred frames some steps then lasted for one of
/// them and some for two, by turns, and that is a stumble anybody can see.
///
/// So the window is asked for its next frame, and that is when everything takes
/// its step: animations by themselves, and what moves with the sound through
/// every(). While nothing moves nobody asks, and nothing wakes up.
class Frames : public QAnimationDriver {
    Q_OBJECT

public:
    static Frames &pace();

    /// This is the window that is looked at. Its monitor sets the pace.
    void follow(QWidget *window);

    /// Take this step with every frame for as long as it returns true. One owner
    /// has one step: asking again while it is being taken changes nothing.
    void every(const QObject *owner, const std::function<bool()> &step);

    /// How long the last frame was, in sixtieths of a second. Whatever moves by so
    /// much "a frame" is meant for a monitor of sixty, and multiplies by this.
    static qreal sixtieths() { return pace().m_sixtieths; }

    /// Nothing moves, and nobody is waiting for a frame.
    bool isResting() const { return !m_asked; }

protected:
    void start() override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    Frames();
    void ask();
    void step();
    qreal frameMs() const;

    struct Step {
        QPointer<const QObject> owner;
        std::function<bool()>   take;
    };

    QPointer<QWidget>  m_window;
    QPointer<QWindow>  m_handle; ///< the one the filter sits on
    std::vector<Step>  m_steps;
    QTimer             m_late;   ///< for when no frame comes
    QElapsedTimer      m_clock;  ///< since the last step
    qreal              m_sixtieths = 1;
    bool               m_asked = false;
    bool               m_stepping = false;
};

} // namespace sp
