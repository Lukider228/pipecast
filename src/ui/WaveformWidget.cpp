#include "ui/WaveformWidget.h"

#include <QContextMenuEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolTip>

#include <algorithm>

namespace sp {
namespace {

/// Высота полоски с флажками точек старта под волной.
constexpr int kRulerHeight = 14;

/// Половина ширины кликабельной зоны флажка.
constexpr int kCueGrab = 7;

QString formatTime(qint64 ms)
{
    const qint64 totalSeconds = ms / 1000;
    const qint64 minutes = totalSeconds / 60;
    const qint64 seconds = totalSeconds % 60;
    if (minutes >= 60) {
        return QStringLiteral("%1:%2:%3")
            .arg(minutes / 60)
            .arg(minutes % 60, 2, 10, QLatin1Char('0'))
            .arg(seconds, 2, 10, QLatin1Char('0'));
    }
    return QStringLiteral("%1:%2").arg(minutes).arg(seconds, 2, 10, QLatin1Char('0'));
}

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
    m_sound = sound;
    m_playFrames = -1;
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
    // Флажки живут в своей полоске, чтобы не перехватывать клики,
    // которыми пользователь просто мотает трек.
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
                         m_sound ? tr("Загружаю…") : tr("Выбери звук"));
        return;
    }

    // Читаем счётчик один раз: декодер может дописывать пики прямо сейчас,
    // и брать его дважды означало бы рисовать по разной длине.
    const size_t peakCount = m_data->peakCount();
    const Peak *peaks = m_data->peaks();

    const int centerY = wave.center().y();
    const int halfH   = wave.height() / 2 - 2;

    // Сколько пиков приходится на всю длину трека, а не на уже
    // декодированную часть: иначе волна «дышала» бы, пока файл читается.
    const qint64 total = totalMs();
    const size_t expectedPeaks = total > 0
        ? size_t(double(total) / 1000.0 * kSampleRate / kPeakBlock)
        : peakCount;
    const size_t peaksForWidth = std::max<size_t>(expectedPeaks, peakCount);

    const QColor waveColor   = pal.color(QPalette::Highlight);
    const QColor playedColor = waveColor.lighter(140);

    // Пока тащат, курсор стоит там, куда ведут: показывать реальную
    // позицию движка значило бы дёргать его между «куда веду» и «куда
    // успел перемотаться».
    const int playX = m_scrubbing
        ? xForMs(m_scrubMs)
        : (m_playFrames >= 0 ? xForMs(m_playFrames * 1000 / kSampleRate) : -1);

    for (int x = 0; x < wave.width(); ++x) {
        const size_t from = size_t(double(x)     / wave.width() * peaksForWidth);
        const size_t to   = size_t(double(x + 1) / wave.width() * peaksForWidth);

        if (from >= peakCount) {
            break; // дальше ещё не декодировано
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

    // Средняя линия — по ней видно тишину.
    painter.setPen(QPen(pal.color(QPalette::Mid), 1));
    painter.drawLine(0, centerY, width(), centerY);

    // --- полоска точек старта ---------------------------------------------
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

            // Флажок: у стартовой по умолчанию он залит, у остальных — контур.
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

    // --- курсор воспроизведения -------------------------------------------
    if (playX >= 0) {
        painter.setPen(QPen(pal.color(QPalette::BrightText), 2));
        painter.drawLine(playX, 0, playX, wave.bottom());
    }

    // --- подсказка под курсором мыши --------------------------------------
    if (m_hoverX >= 0 && m_hoverCue < 0) {
        painter.setPen(QPen(pal.color(QPalette::Mid), 1, Qt::DotLine));
        painter.drawLine(m_hoverX, 0, m_hoverX, wave.bottom());
    }

    // --- время -------------------------------------------------------------
    if (total > 0) {
        painter.setPen(pal.color(QPalette::Disabled, QPalette::Text));
        const QString elapsed = (m_playFrames >= 0)
            ? formatTime(m_playFrames * 1000 / kSampleRate) + QStringLiteral(" / ")
            : QString();
        painter.drawText(wave.adjusted(4, 2, -4, -2), Qt::AlignRight | Qt::AlignTop,
                         elapsed + formatTime(total));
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

    // Остановленный звук запускается именно здесь — один раз, а не на
    // каждом движении мыши.
    Q_EMIT scrubbed(m_scrubMs, true);
}

void WaveformWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (m_scrubbing) {
        m_scrubMs = msAtX(event->pos().x());
        update();
        Q_EMIT scrubbed(m_scrubMs, false);
        QToolTip::showText(event->globalPosition().toPoint(), formatTime(m_scrubMs), this);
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
                           tr("%1 — %2").arg(point.name, formatTime(point.positionMs)),
                           this);
    } else if (totalMs() > 0) {
        QToolTip::showText(event->globalPosition().toPoint(), formatTime(msAtX(x)), this);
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

        menu.addSection(tr("Точка «%1»").arg(point.name));

        QAction *playHere = menu.addAction(tr("Играть отсюда"));
        connect(playHere, &QAction::triggered, this, [this, cue] { Q_EMIT cueActivated(cue); });

        QAction *makeDefault = menu.addAction(tr("Запускать с неё по умолчанию"));
        makeDefault->setCheckable(true);
        makeDefault->setChecked(cue == m_sound->defaultCue());
        connect(makeDefault, &QAction::triggered, this, [this, cue] {
            // Повторный выбор той же точки снимает её — так можно вернуть
            // запуск с начала, не удаляя саму метку.
            Q_EMIT cueSetDefaultRequested(cue == m_sound->defaultCue() ? -1 : cue);
        });

        menu.addSeparator();

        QAction *rename = menu.addAction(tr("Переименовать…"));
        connect(rename, &QAction::triggered, this, [this, cue] { Q_EMIT cueRenameRequested(cue); });

        QAction *remove = menu.addAction(tr("Удалить точку"));
        connect(remove, &QAction::triggered, this, [this, cue] { Q_EMIT cueRemoveRequested(cue); });
    } else {
        const qint64 ms = msAtX(event->pos().x());

        QAction *add = menu.addAction(tr("Поставить точку старта здесь (%1)").arg(formatTime(ms)));
        connect(add, &QAction::triggered, this, [this, ms] { Q_EMIT cueAddRequested(ms); });

        if (m_sound->defaultCue() >= 0) {
            menu.addSeparator();
            QAction *reset = menu.addAction(tr("Запускать с начала"));
            connect(reset, &QAction::triggered, this, [this] { Q_EMIT cueSetDefaultRequested(-1); });
        }
    }

    menu.exec(event->globalPos());
}

} // namespace sp
