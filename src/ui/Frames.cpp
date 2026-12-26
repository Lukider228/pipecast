#include "ui/Frames.h"

#include <QCoreApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QScreen>

#include <algorithm>
#include <cmath>
#include <utility>

namespace sp {
namespace {

/// A window that is covered or minimised gets no frames. What has set out has to
/// arrive all the same, only nobody minds how.
constexpr int kNoFrameMs = 100;
constexpr int kUnseenMs = 60;

/// On Wayland the desktop itself says when it wants the next frame. Elsewhere Qt
/// answers after a few milliseconds of its own, and the clock has to do.
bool desktopSetsThePace()
{
    static const bool does = QGuiApplication::platformName().startsWith(QLatin1String("wayland"));
    return does;
}

} // namespace

Frames &Frames::pace()
{
    // Never taken down: the last animations may outlive everything else here.
    static auto *one = new Frames;
    return *one;
}

Frames::Frames()
{
    m_late.setSingleShot(true);
    m_late.setTimerType(Qt::PreciseTimer);
    connect(&m_late, &QTimer::timeout, this, &Frames::step);
    install();
}

void Frames::follow(QWidget *window) { m_window = window; }

void Frames::every(const QObject *owner, const std::function<bool()> &step)
{
    for (const Step &one : m_steps) {
        if (one.owner == owner) {
            return;
        }
    }
    m_steps.push_back({owner, step});
    ask();
}

void Frames::start()
{
    QAnimationDriver::start();
    ask();
}

qreal Frames::frameMs() const
{
    const QScreen *screen = m_handle ? m_handle->screen() : nullptr;
    return 1000 / std::clamp(screen ? screen->refreshRate() : 60.0, 30.0, 500.0);
}

void Frames::ask()
{
    if (m_asked || m_stepping) {
        return;
    }
    m_asked = true;
    QWindow *handle = m_window ? m_window->windowHandle() : nullptr;
    if (handle != m_handle) {
        if (m_handle) {
            m_handle->removeEventFilter(this);
        }
        m_handle = handle;
        if (handle) {
            handle->installEventFilter(this);
        }
    }
    if (handle && handle->isExposed()) {
        handle->requestUpdate();
        m_late.start(kNoFrameMs);
    } else {
        m_late.start(kUnseenMs);
    }
}

bool Frames::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::UpdateRequest && watched == m_handle && m_asked) {
        step();
        return true; // it was ours; the window would draw all of itself anew
    }
    return QAnimationDriver::eventFilter(watched, event);
}

void Frames::step()
{
    const qreal frame = frameMs();
    const qreal passed = m_clock.isValid() ? qreal(m_clock.nsecsElapsed()) / 1e6 : frame;
    // An answer that comes at once is no frame: nothing has been drawn since the
    // last one, and there was nothing to wait for.
    if (passed < frame * (desktopSetsThePace() ? 0.3 : 0.9)) {
        m_late.start(int(std::ceil(frame - passed)));
        return;
    }
    m_asked = false;
    m_late.stop();
    m_clock.start();
    m_sixtieths = std::clamp(passed, 2.0, 50.0) * 60 / 1000;

    m_stepping = true;
    if (isRunning()) {
        advance();
    }
    // By number: a step may set another one going.
    for (size_t i = 0; i < m_steps.size(); ++i) {
        const Step one = m_steps[i];
        if (!one.owner || !one.take()) {
            m_steps[i].take = {};
        }
    }
    std::erase_if(m_steps, [](const Step &one) { return !one.take; });
    // Drawn at once and not when its turn comes: only a frame that is on its way
    // tells when the next one is wanted.
    if (m_window) {
        QCoreApplication::sendPostedEvents(m_window, QEvent::UpdateRequest);
    }
    m_stepping = false;

    if (isRunning() || !m_steps.empty()) {
        ask();
    }
}

} // namespace sp
