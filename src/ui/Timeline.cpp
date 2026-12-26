#include "ui/Timeline.h"

#include "audio/WaveShape.h"
#include "ui/Controls.h"
#include "ui/Theme.h"
#include "ui/TimeFormat.h"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>

#include <algorithm>
#include <cmath>

namespace sp {
namespace {

/// How near a mark has to be pressed, in pixels.
constexpr int kReach = 7;

/// The strip is never filled to the edge: a loud recording would become a
/// solid bar cut off by the window.
constexpr float kHeadroom = 0.90f;

} // namespace

Timeline::Timeline(QWidget *parent)
    : QWidget(parent)
{
    setFixedHeight(kHeight);
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    connect(Theme::notifier(), &Theme::Notifier::changed, this, [this] {
        m_shape.clear(); // under the overdrive it has another shape
        m_rest = {};
        m_done = {};
        update();
    });
}

// ---------------------------------------------------------------------------
// Contents
// ---------------------------------------------------------------------------

void Timeline::show(const QString &id, const AudioDataPtr &data)
{
    const bool other = id != m_id;
    m_id = id;
    m_data = data;
    m_measured = 0;
    m_shape.clear();
    m_rest = {};
    m_done = {};
    m_hoverMark = -1;
    if (other) {
        m_position = -1;
        m_live.jump(0);
        m_scrubbing = false;
        m_heldMark = -1;
        // The wave opens out from the middle: the change of sound is seen even
        // when two of them look alike.
        m_grow.jump(0);
        m_grow.to(1);
    }
    refreshWhileLoading();
    update();
}

void Timeline::setSound(const Sound &sound, const AudioDataPtr &data)
{
    m_sound = sound;
    show(sound.path(), data);
}

void Timeline::setRecording(const QString &id, const AudioDataPtr &data)
{
    m_sound.reset();
    show(id, data);
}

void Timeline::clear()
{
    m_sound.reset();
    show({}, {});
}

void Timeline::updateSound(const Sound &sound)
{
    if (m_sound) {
        m_sound = sound;
        m_id = sound.path();
        m_hoverMark = -1;
        update();
    }
}

void Timeline::setPrivate(bool on)
{
    if (m_private != on) {
        m_private = on;
        m_done = {};
        update();
    }
}

void Timeline::setPosition(qint64 ms)
{
    const bool was = m_position >= 0;
    const bool is = ms >= 0;
    m_position = ms;
    if (was != is) {
        m_live.to(is ? 1 : 0);
        m_drawn = ms;
        update();
        return;
    }
    if (is) {
        // Only the stretch the playhead has crossed. This comes at every frame,
        // and the rest of the strip has not changed. Crossed since it was last
        // drawn, and not since the last word about it: on a monitor of a hundred
        // frames a song moves by an eighth of a point from one to the next. None of
        // these steps was worth drawing by itself: the playhead stood still until the
        // mouse came over the timeline, and when a frame was late, a new line was
        // drawn further on while the old one stayed where it was.
        const qreal from = xFor(m_drawn);
        const qreal to = xFor(ms);
        if (std::abs(to - from) >= 0.2) {
            m_drawn = ms;
            const int left = int(std::floor(std::min(from, to))) - 3;
            const int right = int(std::ceil(std::max(from, to))) + 3;
            update(left, 0, right - left, waveHeight());
        }
    }
}

void Timeline::refreshWhileLoading()
{
    // The file is decoded faster than it plays, and the wave grows as it goes.
    // The timer lives exactly that long.
    if (!isLoading()) {
        return;
    }
    // Looked at and not held: a sound that is held by somebody stays in memory.
    QTimer::singleShot(60, this, [this, loading = std::weak_ptr(m_data)] {
        if (loading.lock() != m_data) {
            return; // another sound has been opened meanwhile
        }
        m_shape.clear();
        m_rest = {};
        m_done = {};
        update();
        refreshWhileLoading();
    });
}

void Timeline::setEchoes(const QList<qint64> &positions)
{
    if (m_echoes != positions) {
        m_echoes = positions;
        update(0, 0, width(), waveHeight());
    }
}

// ---------------------------------------------------------------------------
// Geometry
// ---------------------------------------------------------------------------

qint64 Timeline::durationMs() const
{
    if (m_data && m_data->totalFrames() > 0) {
        return m_data->durationMs();
    }
    return m_sound ? m_sound->durationMs() : 0;
}

qreal Timeline::xFor(qint64 ms) const
{
    const qint64 total = durationMs();
    return total > 0 ? std::clamp(qreal(ms) / qreal(total), 0.0, 1.0) * width() : 0;
}

qint64 Timeline::msAt(qreal x) const
{
    return qint64(std::clamp(x / std::max(1, width()), 0.0, 1.0) * qreal(durationMs()));
}

QRect Timeline::labelRect(int index) const
{
    if (!m_sound || index < 0 || index >= m_sound->cuePoints().size()) {
        return {};
    }
    const CuePoint &mark = m_sound->cuePoints().at(index);
    const int x = int(xFor(mark.positionMs));
    const int text = QFontMetrics(Theme::text(14)).horizontalAdvance(mark.name);
    return QRect(x - 2, waveHeight(), 15 + text + 8, kLane);
}

int Timeline::markAt(const QPoint &point) const
{
    // The marks live in a lane of their own, so that pressing the wave near
    // one of them still means "play from here".
    if (!m_sound || point.y() < waveHeight()) {
        return -1;
    }
    for (int i = int(m_sound->cuePoints().size()) - 1; i >= 0; --i) {
        if (labelRect(i).adjusted(-kReach, 0, 0, 0).contains(point)) {
            return i;
        }
    }
    return -1;
}

// ---------------------------------------------------------------------------
// The outline
// ---------------------------------------------------------------------------

void Timeline::measure()
{
    const int columns = std::max(1, int(width() * devicePixelRatioF()));
    if (int(m_shape.size()) == columns) {
        return;
    }
    m_shape.assign(size_t(columns), 0.0f);
    if (!m_data || m_data->peakCount() == 0) {
        return;
    }

    // The counters are read once: the decoder may be adding to them right now.
    const size_t  peakCount = m_data->peakCount();
    const Peak   *peaks     = m_data->peaks();
    const int64_t available = m_data->availableFrames();
    const int64_t total     = std::max<int64_t>(m_data->totalFrames(), 1);
    const double  perColumn = double(total) / columns;
    m_measured = peakCount;

    if (perColumn >= kPeakBlock * 2) {
        // A long recording: several blocks fall on every column.
        for (int i = 0; i < columns; ++i) {
            const auto from = size_t(i * perColumn / kPeakBlock);
            const auto to = std::min(peakCount, size_t((i + 1) * perColumn / kPeakBlock) + 1);
            if (from >= peakCount) {
                break; // not decoded yet
            }
            int top = 0;
            double energy = 0;
            for (size_t b = from; b < to; ++b) {
                top = std::max({top, int(peaks[b].max), -int(peaks[b].min)});
                energy += double(peaks[b].rms) * peaks[b].rms;
            }
            m_shape[size_t(i)] = waveShape(float(top) / 32768.0f,
                                           float(std::sqrt(energy / double(to - from)) / 32768.0));
        }
    } else {
        // A short one: a block would be a visible step, so the samples
        // themselves are looked at. The window is never narrower than ten
        // milliseconds — below that it stops being an outline and follows the
        // oscillation.
        const int16_t *samples = m_data->samples();
        const double half = std::max(perColumn, 480.0) / 2;
        for (int i = 0; i < columns; ++i) {
            const double centre = (i + 0.5) * perColumn;
            const auto from = int64_t(std::max(0.0, centre - half));
            const auto to = std::min(available, int64_t(centre + half) + 1);
            if (from >= to) {
                break;
            }
            int top = 0;
            double energy = 0;
            for (int64_t f = from; f < to; ++f) {
                const int l = samples[f * kChannels];
                const int r = samples[f * kChannels + 1];
                top = std::max({top, std::abs(l), std::abs(r)});
                energy += double(l) * l + double(r) * r;
            }
            m_shape[size_t(i)] = waveShape(float(top) / 32768.0f,
                float(std::sqrt(energy / double((to - from) * 2)) / 32768.0));
        }
    }

    // Adjacent columns of a dense recording differ by chance rather than by
    // anything one could hear, and the edge comes out as a fringe of needles.
    std::vector<float> smooth(m_shape.size());
    const int reach = std::max(1, int(std::lround(1.5 * devicePixelRatioF())));
    for (int i = 0; i < columns; ++i) {
        float sum = 0;
        float weight = 0;
        for (int d = -reach; d <= reach; ++d) {
            const int j = i + d;
            if (j >= 0 && j < columns) {
                const float w = float(reach + 1 - std::abs(d));
                sum += m_shape[size_t(j)] * w;
                weight += w;
            }
        }
        smooth[size_t(i)] = sum / weight;
    }
    m_shape.swap(smooth);
    if (Theme::nuclear()) {
        // As it goes out: six times higher, and cut off flat where it does not
        // fit. The teeth are what it sounds like.
        for (int i = 0; i < int(m_shape.size()); ++i) {
            const float torn = i / 3 % 2 ? 0.86f : 1.0f;
            m_shape[size_t(i)] = std::min(1.0f, m_shape[size_t(i)] * 6) * (m_shape[size_t(i)] > 0.17f ? torn : 1.0f);
        }
    }
}

const QPixmap &Timeline::wave(bool played)
{
    QPixmap &pixmap = played ? m_done : m_rest;
    const qreal ratio = devicePixelRatioF();
    const QSize size = QSize(width(), waveHeight()) * ratio;
    if (!pixmap.isNull() && pixmap.size() == size) {
        return pixmap;
    }
    measure();

    // Drawn once and then only copied: a path of two thousand points sixty
    // times a second is a lot of work for a picture that does not change.
    pixmap = QPixmap(size);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);

    const qreal middle = size.height() / 2.0;
    const qreal least = 0.75 * ratio; // silence is a thin line, not nothing
    const auto count = int(m_shape.size());
    QPainterPath outline;
    outline.moveTo(0, middle - least);
    for (int i = 0; i < count; ++i) {
        outline.lineTo(i + 0.5, middle - std::max(least, qreal(m_shape[size_t(i)]) * middle * kHeadroom));
    }
    outline.lineTo(count, middle);
    for (int i = count - 1; i >= 0; --i) {
        outline.lineTo(i + 0.5, middle + std::max(least, qreal(m_shape[size_t(i)]) * middle * kHeadroom));
    }
    outline.closeSubpath();

    const Look &l = Theme::now();
    const QColor own = l.dark ? QColor(l.own) : l.mute;
    painter.fillPath(outline, !played ? QBrush(l.wave)
                              : m_private ? QBrush(own) : Theme::accentFill(QRectF(QPointF(0, 0), size)));
    painter.end();
    pixmap.setDevicePixelRatio(ratio);
    return pixmap;
}

void Timeline::resizeEvent(QResizeEvent *)
{
    m_shape.clear();
    m_rest = {};
    m_done = {};
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------

void Timeline::paintEvent(QPaintEvent *event)
{
    QPainter painter(this);
    const Look &l = Theme::now();
    const int waveBottom = waveHeight();
    painter.fillRect(rect(), l.side);
    painter.fillRect(QRect(0, 0, width(), waveBottom), l.well);
    painter.fillRect(QRect(0, 0, width(), 1), l.line);

    if (!m_data) {
        // The line of silence every wave here has through its middle. Without
        // it the empty strip looks like something that has failed to load.
        painter.fillRect(QRect(0, waveBottom / 2, width(), 1), l.line);
        return;
    }
    if (m_data->isFailed() || (m_data->peakCount() == 0 && m_data->isComplete())) {
        painter.setFont(Theme::text(15));
        painter.setPen(l.mute);
        painter.drawText(QRect(0, 0, width(), waveBottom), Qt::AlignCenter,
                         tr("This file could not be read"));
        return;
    }

    // --- the wave ---
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const qreal grow = m_grow.value();
    const QRectF whole(0, 0, width(), waveBottom);
    const QRectF grown(0, waveBottom / 2.0 * (1 - grow), width(), std::max(1.0, waveBottom * grow));
    const auto lay = [&](bool played, const QRectF &clip, qreal opacity) {
        if (clip.isEmpty() || opacity <= 0) {
            return;
        }
        painter.save();
        painter.setClipRect(clip, Qt::IntersectClip);
        painter.setOpacity(opacity);
        const QPixmap &picture = wave(played);
        if (grow < 1) {
            painter.drawPixmap(grown, picture, QRectF(QPointF(0, 0), QSizeF(picture.size())));
        } else {
            painter.drawPixmap(0, 0, picture);
        }
        painter.restore();
    };
    const qreal head = m_position >= 0 ? xFor(m_position) : -1;
    if (head >= 0) {
        // What is still to come steps back. The two are close relatives, and it is
        // this that tells them apart.
        lay(false, QRectF(head, 0, width() - head, waveBottom), 1 - 0.5 * m_live.value());
        lay(false, QRectF(0, 0, head, waveBottom), 1 - m_live.value());
        lay(true, QRectF(0, 0, head, waveBottom), m_live.value());
    } else {
        lay(false, whole, 1);
    }

    painter.setRenderHint(QPainter::Antialiasing);

    // --- the marks ---
    if (m_sound && event->rect().bottom() >= 0) {
        const auto &marks = m_sound->cuePoints();
        for (int i = 0; i < marks.size(); ++i) {
            const qreal x = xFor(marks.at(i).positionMs);
            const bool first = i == m_sound->defaultCue();
            const bool held = i == m_heldMark || i == m_hoverMark;
            const QColor ink = first || held ? l.text : l.mute;
            painter.setPen(QPen(ink, 1, Qt::CustomDashLine));
            QPen dashes(ink, 1);
            dashes.setDashPattern({3, 3});
            painter.setPen(dashes);
            painter.drawLine(QPointF(x, 1), QPointF(x, waveBottom + 2));

            QPainterPath flag;
            flag.moveTo(x, waveBottom + 3);
            flag.lineTo(x + 9, waveBottom + 8.5);
            flag.lineTo(x, waveBottom + 14);
            flag.closeSubpath();
            painter.setPen(QPen(ink, 1.2));
            // Filled where the sound begins, an outline for the rest.
            painter.setBrush(first ? QBrush(ink) : Qt::NoBrush);
            painter.drawPath(flag);

            painter.setFont(Theme::text(14));
            painter.setPen(ink);
            painter.drawText(QRectF(x + 14, waveBottom - 1, width() - x, kLane),
                             int(Qt::AlignLeft | Qt::AlignVCenter) | Qt::TextSingleLine, marks.at(i).name);
        }
    }

    // --- the playhead ---
    //
    // And a fainter one for every other copy of the same sound: with several on
    // top of each other one sees that there are several.
    for (const qint64 echo : std::as_const(m_echoes)) {
        painter.fillRect(QRectF(xFor(echo) - 0.5, 1, 1, waveBottom - 1), Theme::faded(l.text, 0.55 * m_live.value()));
    }
    if (head >= 0) {
        painter.fillRect(QRectF(head - 1, 1, 2, waveBottom - 1), Theme::faded(l.text, m_live.value()));
    }

    // --- where the mouse is pointing ---
    if (m_hoverX >= 0 && m_hoverMark < 0 && m_heldMark < 0 && m_hover.value() > 0 && durationMs() > 0) {
        painter.setOpacity(m_hover.value());
        QPen dots(l.text, 1);
        dots.setDashPattern({1, 3});
        painter.setPen(dots);
        const bool lane = m_sound && !m_scrubbing && mapFromGlobal(QCursor::pos()).y() >= waveBottom;
        painter.drawLine(QPointF(m_hoverX, 1), QPointF(m_hoverX, lane ? height() : waveBottom));

        const QString when = formatPosition(msAt(m_hoverX));
        const QString words = lane ? tr("mark at %1").arg(when) : when;
        painter.setFont(Theme::text(14, 500));
        const int wide = painter.fontMetrics().horizontalAdvance(words) + 14;
        const qreal left = m_hoverX + 8 + wide > width() ? m_hoverX - 8 - wide : m_hoverX + 8;
        const QRectF bubble(left, 6, wide, 22);
        Draw::round(painter, bubble, 4, l.text);
        painter.setPen(l.ground);
        painter.drawText(bubble, Qt::AlignCenter, words);
    }
}

// ---------------------------------------------------------------------------
// The mouse
// ---------------------------------------------------------------------------

void Timeline::mousePressEvent(QMouseEvent *event)
{
    if (durationMs() <= 0) {
        return;
    }
    const QPoint at = event->position().toPoint();
    const int mark = markAt(at);

    if (event->button() == Qt::RightButton) {
        if (mark >= 0) {
            Q_EMIT markMenuRequested(mark, event->globalPosition().toPoint());
        } else if (m_sound) {
            Q_EMIT markAdded(msAt(event->position().x()));
        }
        return;
    }
    if (event->button() != Qt::LeftButton) {
        return;
    }
    if (mark >= 0) {
        m_heldMark = mark;
        m_heldFrom = event->position().x();
        m_markMoved = false;
        return;
    }
    if (m_sound && at.y() >= waveHeight()) {
        Q_EMIT markAdded(msAt(event->position().x()));
        return;
    }
    m_scrubbing = true;
    m_hoverX = std::clamp(event->position().x(), 0.0, qreal(width()));
    Q_EMIT scrubbed(msAt(m_hoverX), false);
    update();
}

void Timeline::mouseMoveEvent(QMouseEvent *event)
{
    const qreal x = std::clamp(event->position().x(), 0.0, qreal(width()));
    if (m_heldMark >= 0) {
        // A press that shakes is still a press.
        if (!m_markMoved && std::abs(x - m_heldFrom) < 4) {
            return;
        }
        m_markMoved = true;
        if (m_sound) {
            m_sound->moveCuePoint(m_heldMark, msAt(x));
            update();
        }
        return;
    }
    m_hoverX = x;
    if (m_scrubbing) {
        Q_EMIT scrubbed(msAt(x), false);
        update();
        return;
    }
    const int mark = markAt(event->position().toPoint());
    if (mark != m_hoverMark) {
        m_hoverMark = mark;
        setCursor(mark >= 0 ? Qt::SizeHorCursor : Qt::PointingHandCursor);
        setToolTip(mark >= 0 && m_sound
                       ? tr("%1, %2. Press to play from it, drag to move it")
                             .arg(m_sound->cuePoints().at(mark).name,
                                  formatPosition(m_sound->cuePoints().at(mark).positionMs))
                       : QString());
    }
    m_hover.to(1);
    update();
}

void Timeline::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        return;
    }
    if (m_heldMark >= 0) {
        const int mark = m_heldMark;
        m_heldMark = -1;
        if (!m_markMoved) {
            Q_EMIT markActivated(mark);
        } else if (m_sound && mark < m_sound->cuePoints().size()) {
            Q_EMIT markMoved(mark, m_sound->cuePoints().at(mark).positionMs);
        }
        update();
        return;
    }
    if (m_scrubbing) {
        m_scrubbing = false;
        Q_EMIT scrubbed(msAt(std::clamp(event->position().x(), 0.0, qreal(width()))), true);
        update();
    }
}

void Timeline::leaveEvent(QEvent *)
{
    m_hoverMark = -1;
    m_hover.to(0);
}

} // namespace sp
