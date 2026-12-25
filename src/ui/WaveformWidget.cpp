#include "ui/WaveformWidget.h"

#include "ui/TimeFormat.h"

#include <QContextMenuEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>

#include <algorithm>

namespace sp {
namespace {

/// The height of the strip holding the cue point flags under the wave.
constexpr int kRulerHeight = 14;

/// Half the width of a flag's clickable area.
constexpr int kCueGrab = 7;

} // namespace

WaveformWidget::WaveformWidget(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    setFixedHeight(kPreferredHeight);
}

void WaveformWidget::setSound(const Sound *sound)
{
    // The same sound with, say, one more cue point: playback goes on, so
    // its cursor stays where it is.
    const bool same = sound && m_sound && sound->path() == m_sound->path();
    if (!same) {
        m_playFrames = -1;
    }
    m_sound = sound ? std::optional<Sound>(*sound) : std::nullopt;
    m_hoverCue = -1;
    update();
}

void WaveformWidget::setAudioData(const AudioDataPtr &data)
{
    m_data = data;
    update();
}

void WaveformWidget::setPlayPosition(qint64 frames)
{
    if (m_playFrames == frames) {
        return;
    }
    m_playFrames = frames;
    update();
}

qint64 WaveformWidget::totalMs() const
{
    if (m_data && m_data->totalFrames() > 0) {
        return m_data->durationMs();
    }
    if (m_sound && m_sound->durationMs() > 0) {
        return m_sound->durationMs();
    }
    return 0;
}

QRect WaveformWidget::waveRect() const
{
    return rect().adjusted(0, 0, 0, -kRulerHeight);
}

QRect WaveformWidget::rulerRect() const
{
    return QRect(0, height() - kRulerHeight, width(), kRulerHeight);
}

qint64 WaveformWidget::msAtX(int x) const
{
    const qint64 total = totalMs();
    if (total <= 0 || width() <= 1) {
        return 0;
    }
    const double ratio = std::clamp(double(x) / double(width() - 1), 0.0, 1.0);
    return qint64(ratio * double(total));
}

int WaveformWidget::xForMs(qint64 ms) const
{
    const qint64 total = totalMs();
    if (total <= 0) {
        return 0;
    }
    const double ratio = std::clamp(double(ms) / double(total), 0.0, 1.0);
    return int(ratio * double(width() - 1));
}

int WaveformWidget::cueAtPosition(const QPoint &point) const
{
    if (!m_sound) {
        return -1;
    }
    // The flags live in a strip of their own so as not to intercept the
    // clicks with which the user is merely scrubbing the track.
    if (!rulerRect().contains(point)) {
        return -1;
    }

    const QList<CuePoint> &cues = m_sound->cuePoints();
    for (int i = 0; i < cues.size(); ++i) {
        if (std::abs(xForMs(cues.at(i).positionMs) - point.x()) <= kCueGrab) {
            return i;
        }
    }
    return -1;
}

void WaveformWidget::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, false);

    const QPalette &pal = palette();
    const QRect wave = waveRect();

    painter.fillRect(rect(), pal.base());

    if (!m_data || m_data->peakCount() == 0) {
        painter.setPen(pal.color(QPalette::Disabled, QPalette::Text));
        painter.drawText(rect(), Qt::AlignCenter,
                         !m_sound ? tr("Choose a sound")
                         : m_data && m_data->isFailed() ? tr("This file could not be read")
                                                        : tr("Loading…"));
        return;
    }

    // The counter is read once: the decoder may be appending peaks right
    // now, and taking it twice would mean drawing to two different
    // lengths.
    const size_t peakCount = m_data->peakCount();
    const Peak *peaks = m_data->peaks();

    const int centerY = wave.center().y();
    const int halfH   = wave.height() / 2 - 2;

    // How many peaks fall across the whole length of the track rather
    // than across the part already decoded: otherwise the wave would
    // "breathe" while the file was being read.
    const qint64 total = totalMs();
    const size_t expectedPeaks = total > 0
        ? size_t(double(total) / 1000.0 * kSampleRate / kPeakBlock)
        : peakCount;
    const size_t peaksForWidth = std::max<size_t>(expectedPeaks, peakCount);

    const QColor waveColor   = pal.color(QPalette::Highlight);
    const QColor playedColor = waveColor.lighter(140);

    // While a drag is under way the cursor stands where it is being led:
    // showing the engine's real position would jerk it between "where I am
    // going" and "where it has managed to seek to".
    const int playX = m_scrubbing
        ? xForMs(m_scrubMs)
        : (m_playFrames >= 0 ? xForMs(m_playFrames * 1000 / kSampleRate) : -1);

    for (int x = 0; x < wave.width(); ++x) {
        const size_t from = size_t(double(x)     / wave.width() * peaksForWidth);
        const size_t to   = size_t(double(x + 1) / wave.width() * peaksForWidth);

        if (from >= peakCount) {
            break; // past this point nothing is decoded yet
        }

        int16_t lo = 0;
        int16_t hi = 0;
        for (size_t i = from; i < std::min(to + 1, peakCount); ++i) {
            lo = std::min(lo, peaks[i].min);
            hi = std::max(hi, peaks[i].max);
        }

        const int top    = centerY - int(double(hi) / 32768.0 * halfH);
        const int bottom = centerY - int(double(lo) / 32768.0 * halfH);

        painter.setPen(x <= playX ? playedColor : waveColor);
        painter.drawLine(x, top, x, std::max(bottom, top + 1));
    }

    // The centre line — silence is visible against it.
    painter.setPen(QPen(pal.color(QPalette::Mid), 1));
    painter.drawLine(0, centerY, width(), centerY);

    // --- the cue point strip -----------------------------------------------
    const QRect ruler = rulerRect();
    painter.fillRect(ruler, pal.color(QPalette::AlternateBase));

    if (m_sound) {
        const QList<CuePoint> &cues = m_sound->cuePoints();
        for (int i = 0; i < cues.size(); ++i) {
            const int x = xForMs(cues.at(i).positionMs);
            const bool isDefault = (i == m_sound->defaultCue());
            const bool isHover   = (i == m_hoverCue);

            QColor color = isDefault ? pal.color(QPalette::Highlight)
                                     : pal.color(QPalette::Text);
            if (isHover) {
                color = color.lighter(150);
            }

            painter.setPen(QPen(color, isDefault ? 2 : 1, Qt::DashLine));
            painter.drawLine(x, 0, x, ruler.top());

            // The flag: filled for the default start, an outline for the
            // rest.
            QPainterPath flag;
            flag.moveTo(x, ruler.top() + 2);
            flag.lineTo(x + 9, ruler.top() + 6);
            flag.lineTo(x, ruler.top() + 10);
            flag.closeSubpath();

            painter.setPen(QPen(color, 1));
            if (isDefault) {
                painter.fillPath(flag, color);
            } else {
                painter.drawPath(flag);
            }
        }
    }

    // --- the playback cursor -----------------------------------------------
    if (playX >= 0) {
        painter.setPen(QPen(pal.color(QPalette::BrightText), 2));
        painter.drawLine(playX, 0, playX, wave.bottom());
    }

    // --- the hint under the mouse cursor -----------------------------------
    if (m_hoverX >= 0 && m_hoverCue < 0) {
        painter.setPen(QPen(pal.color(QPalette::Mid), 1, Qt::DotLine));
        painter.drawLine(m_hoverX, 0, m_hoverX, wave.bottom());
    }

    // --- the time ----------------------------------------------------------
    if (total > 0) {
        painter.setPen(pal.color(QPalette::Disabled, QPalette::Text));
        const QString elapsed = (m_playFrames >= 0)
            ? formatPosition(m_playFrames * 1000 / kSampleRate) + QStringLiteral(" / ")
            : QString();
        painter.drawText(wave.adjusted(4, 2, -4, -2), Qt::AlignRight | Qt::AlignTop,
                         elapsed + formatPosition(total));
    }
}

void WaveformWidget::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton || totalMs() <= 0) {
        QWidget::mousePressEvent(event);
        return;
    }

    const int cue = cueAtPosition(event->pos());
    if (cue >= 0) {
        Q_EMIT cueActivated(cue);
        return;
    }

    m_scrubbing = true;
    m_scrubMs = msAtX(event->pos().x());
    setCursor(Qt::ClosedHandCursor);
    update();

    Q_EMIT scrubbed(m_scrubMs, false);
}

void WaveformWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (!m_scrubbing) {
        QWidget::mouseReleaseEvent(event);
        return;
    }

    m_scrubbing = false;
    setCursor(Qt::PointingHandCursor);
    update();

    // A stopped sound is started right here — once, rather than on every
    // movement of the mouse.
    Q_EMIT scrubbed(m_scrubMs, true);
}

void WaveformWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (m_scrubbing) {
        m_scrubMs = msAtX(event->pos().x());
        update();
        Q_EMIT scrubbed(m_scrubMs, false);
        QToolTip::showText(event->globalPosition().toPoint(), formatPosition(m_scrubMs), this);
        return;
    }

    const int cue = cueAtPosition(event->pos());
    const int x   = event->pos().x();

    if (cue != m_hoverCue || x != m_hoverX) {
        m_hoverCue = cue;
        m_hoverX   = x;
        update();
    }

    if (cue >= 0 && m_sound) {
        const CuePoint &point = m_sound->cuePoints().at(cue);
        QToolTip::showText(event->globalPosition().toPoint(),
                           tr("%1 — %2").arg(point.name, formatPosition(point.positionMs)),
                           this);
    } else if (totalMs() > 0) {
        QToolTip::showText(event->globalPosition().toPoint(), formatPosition(msAtX(x)), this);
    }

    QWidget::mouseMoveEvent(event);
}

void WaveformWidget::leaveEvent(QEvent *event)
{
    m_hoverCue = -1;
    m_hoverX   = -1;
    update();
    QWidget::leaveEvent(event);
}

void WaveformWidget::contextMenuEvent(QContextMenuEvent *event)
{
    if (!m_sound || totalMs() <= 0) {
        return;
    }

    const int cue = cueAtPosition(event->pos());
    QMenu menu(this);

    if (cue >= 0) {
        const CuePoint &point = m_sound->cuePoints().at(cue);

        menu.addSection(tr("Point \"%1\"").arg(point.name));

        QAction *playHere = menu.addAction(tr("Play from here"));
        connect(playHere, &QAction::triggered, this, [this, cue] { Q_EMIT cueActivated(cue); });

        QAction *makeDefault = menu.addAction(tr("Start from it by default"));
        makeDefault->setCheckable(true);
        makeDefault->setChecked(cue == m_sound->defaultCue());
        connect(makeDefault, &QAction::triggered, this, [this, cue] {
            // Choosing the same point again clears it — that is how you
            // get back to starting from the beginning without deleting the
            // marker itself.
            Q_EMIT cueSetDefaultRequested(cue == m_sound->defaultCue() ? -1 : cue);
        });

        menu.addSeparator();

        QAction *rename = menu.addAction(tr("Rename…"));
        connect(rename, &QAction::triggered, this, [this, cue] { Q_EMIT cueRenameRequested(cue); });

        QAction *remove = menu.addAction(tr("Delete point"));
        connect(remove, &QAction::triggered, this, [this, cue] { Q_EMIT cueRemoveRequested(cue); });
    } else {
        const qint64 ms = msAtX(event->pos().x());

        QAction *add = menu.addAction(tr("Put a cue point here (%1)").arg(formatPosition(ms)));
        connect(add, &QAction::triggered, this, [this, ms] { Q_EMIT cueAddRequested(ms); });

        if (m_sound->defaultCue() >= 0) {
            menu.addSeparator();
            QAction *reset = menu.addAction(tr("Start from the beginning"));
            connect(reset, &QAction::triggered, this, [this] { Q_EMIT cueSetDefaultRequested(-1); });
        }
    }

    menu.exec(event->globalPos());
}

} // namespace sp
