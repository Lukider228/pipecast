#include "ui/Equalizer.h"

#include "ui/Controls.h"
#include "ui/Frames.h"
#include "ui/Theme.h"

#include <QImage>
#include <QPaintEvent>
#include <QPainter>
#include <QVariantAnimation>

#include <algorithm>
#include <cmath>
#include <utility>

namespace sp {
namespace {

/// The colours of the categories in the order of the rainbow, from the warm ones
/// for the bass to the cold ones. They are the theme's own, so the wall of lamps
/// belongs to the window it stands in; under the overdrive all of them are fire.
constexpr int kRainbow[] = {6, 2, 7, 3, 4, 5, 0, 1};

} // namespace

Equalizer::Equalizer(Kind kind, QWidget *parent)
    : QWidget(parent)
    , m_kind(kind)
    , m_dying(new QVariantAnimation(this))
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    // It paints all of itself, the corners included. Otherwise the page under it
    // would be painted anew for every frame, only to be covered.
    setAttribute(Qt::WA_OpaquePaintEvent);
    m_dying->setDuration(700);
    m_dying->setStartValue(0.0);
    m_dying->setEndValue(1.0);
    connect(m_dying, &QVariantAnimation::valueChanged, this, [this] {
        const auto n = float(Frames::sixtieths());
        for (size_t i = 0; i < m_level.size(); ++i) {
            m_level[i] *= std::pow(0.86f, n);
            m_top[i] = std::max(m_level[i], m_top[i] - 0.03f * n);
        }
        refresh();
    });
    connect(m_dying, &QVariantAnimation::finished, this, [this] {
        std::fill(m_level.begin(), m_level.end(), 0.0f);
        std::fill(m_top.begin(), m_top.end(), 0.0f);
        refresh();
    });
    connect(Theme::notifier(), &Theme::Notifier::changed, this, [this] {
        m_lit = {};
        update();
    });
    fit();
}

void Equalizer::setHint(const QString &text)
{
    if (m_hint != text) {
        m_hint = text;
        update();
    }
}

void Equalizer::feed(const float *samples, float sixtieths)
{
    m_dying->stop();
    const float n = sixtieths;
    const float up = 1 - std::pow(1 - 0.62f, n);
    const std::vector<float> &now = m_spectrum.of(samples);
    for (size_t i = 0; i < m_level.size(); ++i) {
        // Up at once, down in its own time: the other way round it would be a
        // flicker one cannot follow.
        const float was = m_level[i];
        m_level[i] = now[i] > was ? was + (now[i] - was) * up : std::max(now[i], was - 0.028f * n);
        if (m_level[i] >= m_top[i]) {
            m_top[i] = m_level[i];
            m_fall[i] = -0.006f; // it hangs for a moment before it drops
        } else {
            m_fall[i] += 0.0009f * n;
            m_top[i] = std::max(m_level[i], m_top[i] - std::max(0.0f, m_fall[i]) * n);
        }
    }
    refresh();
}

Equalizer::Shown Equalizer::shownIn(size_t column) const
{
    Shown shown;
    shown.lamps = int(std::lround(m_level[column] * float(m_lamps)));
    const int top = std::min(m_lamps - 1, int(m_top[column] * float(m_lamps)));
    shown.top = top > 0 && top >= shown.lamps ? top : 0;
    return shown;
}

/// A wall as wide as the screen changes by a few lamps from one frame to the
/// next. Painted whole sixty times a second it took a seventh of a processor
/// core; like this it takes a fraction of that.
void Equalizer::refresh()
{
    QRegion changed;
    const int bottom = height() - m_edge;
    bool any = false;
    bool was = false;
    for (size_t column = 0; column < m_level.size(); ++column) {
        const Shown now = shownIn(column);
        const Shown before = m_shown[column];
        any = any || now != Shown{};
        was = was || before != Shown{};
        if (now == before) {
            continue;
        }
        const auto lamps = [&](int from, int to) {
            if (to > from) {
                changed += QRect(m_left + int(column) * m_step - 1, bottom - to * m_row, m_wide + 2, (to - from) * m_row);
            }
        };
        lamps(std::min(now.lamps, before.lamps), std::max(now.lamps, before.lamps));
        if (now.top != before.top) {
            lamps(before.top, before.top + (before.top > 0));
            lamps(now.top, now.top + (now.top > 0));
        }
        m_shown[column] = now;
    }
    if (any != was && !m_hint.isEmpty()) {
        update(); // the words come or go with the light
    } else if (!changed.isEmpty()) {
        update(changed);
    }
}

void Equalizer::rest()
{
    if (m_dying->state() != QAbstractAnimation::Running
        && std::any_of(m_top.begin(), m_top.end(), [](float top) { return top > 0; })) {
        m_dying->start();
    }
}

void Equalizer::hideEvent(QHideEvent *)
{
    m_dying->stop();
    std::fill(m_level.begin(), m_level.end(), 0.0f);
    std::fill(m_top.begin(), m_top.end(), 0.0f);
    std::fill(m_shown.begin(), m_shown.end(), Shown{});
}

void Equalizer::resizeEvent(QResizeEvent *) { fit(); }

void Equalizer::fit()
{
    if (m_kind == Kind::Strip) {
        m_edge = 7;
        m_step = 9;
        m_wide = 6;
        m_row = 4;
        m_lamp = 3;
    } else {
        const double scale = std::clamp(std::min(width() / 700.0, height() / 260.0), 1.0, 1.7);
        m_step = int(std::lround(14 * scale));
        m_wide = int(std::lround(10 * scale));
        m_row = int(std::lround(8 * scale));
        m_lamp = int(std::lround(5 * scale));
    }
    const int columns = std::max(8, (width() - m_edge * 2 + m_step - m_wide) / m_step);
    m_lamps = std::max(4, (height() - m_edge * 2 + m_row - m_lamp) / m_row);
    m_left = (width() - columns * m_step + m_step - m_wide) / 2;
    if (columns != int(m_level.size())) {
        m_spectrum.setBands(columns);
        // What is lit stays lit, only over another number of columns: stretched by
        // the edge of the window, it went dark at every step.
        for (std::vector<float> *values : {&m_level, &m_top, &m_fall}) {
            std::vector<float> spread(size_t(columns), 0.0f);
            for (size_t i = 0; i < spread.size() && !values->empty(); ++i) {
                spread[i] = (*values)[i * values->size() / spread.size()];
            }
            *values = std::move(spread);
        }
        m_shown.resize(size_t(columns));
    }
    for (size_t column = 0; column < m_shown.size(); ++column) {
        m_shown[column] = shownIn(column);
    }
    m_lit = {};
    update();
}

QColor Equalizer::colourOf(int column) const
{
    const qreal across = m_level.size() < 2 ? 0 : qreal(column) / qreal(m_level.size() - 1);
    if (const Look &l = Theme::now(); l.shines()) {
        return Theme::mix(l.from, l.to, across); // such a look has a rainbow of its own
    }
    constexpr int count = int(std::size(kRainbow));
    const qreal at = across * (count - 1);
    const int from = std::min(int(at), count - 2);
    return Theme::mix(Theme::hue(kRainbow[from]), Theme::hue(kRainbow[from + 1]), at - from);
}

/// The whole wall twice, lit and dark, once and for all; a frame is then cut out
/// of the two. Neither lets anything through, so that cutting is copying.
void Equalizer::draw()
{
    const qreal ratio = devicePixelRatioF();
    const Look &l = Theme::now();
    const QColor off = Theme::mix(l.well, l.groove, l.dark ? 0.34 : 0.45);
    const int bottom = height() - m_edge;
    for (const bool on : {true, false}) {
        QImage wall(size() * ratio, QImage::Format_RGB32);
        wall.setDevicePixelRatio(ratio);
        wall.fill(m_behind ? m_behind() : palette().color(QPalette::Window)); // what is behind the corners
        QPainter painter(&wall);
        painter.setRenderHint(QPainter::Antialiasing);
        Draw::round(painter, rect(), m_kind == Kind::Strip ? 7 : 10, l.well);
        for (int column = 0; column < columns(); ++column) {
            const QColor colour = colourOf(column);
            for (int lamp = 0; lamp < m_lamps; ++lamp) {
                const QRectF where(m_left + column * m_step, bottom - lamp * m_row - m_lamp, m_wide, m_lamp);
                const qreal high = qreal(lamp) / m_lamps;
                // A little deeper at the foot and lighter at the top: the height
                // is read by the light as well.
                Draw::round(painter, where, m_kind == Kind::Strip ? 1.0 : 1.6, !on ? off
                            : high < 0.5 ? Theme::mix(colour, l.well, (0.5 - high) * 0.5)
                                         : Theme::mix(colour, l.text, (high - 0.5) * 0.7));
            }
        }
        painter.end();
        (on ? m_lit : m_dark) = QPixmap::fromImage(std::move(wall));
    }
}

void Equalizer::paintEvent(QPaintEvent *event)
{
    if (m_lit.isNull()) {
        draw();
    }
    QPainter painter(this);
    painter.setCompositionMode(QPainter::CompositionMode_Source);
    const qreal ratio = m_lit.devicePixelRatio();
    const auto copy = [&](const QPixmap &wall, const QRect &where) {
        painter.drawPixmap(QRectF(where), wall, QRectF(QPointF(where.topLeft()) * ratio, QSizeF(where.size()) * ratio));
    };
    const int bottom = height() - m_edge;
    bool any = false;
    for (const Shown &shown : m_shown) {
        any = any || shown != Shown{};
    }
    for (const QRect &part : event->region()) {
        copy(m_dark, part);
        const int first = std::max(0, (part.left() - m_left) / m_step - 1);
        const int last = std::min(columns() - 1, (part.right() - m_left) / m_step + 1);
        for (int column = first; any && column <= last; ++column) {
            const Shown shown = m_shown[size_t(column)];
            const auto light = [&](int from, int to) {
                const QRect where = QRect(m_left + column * m_step - 1, bottom - to * m_row, m_wide + 2,
                                          (to - from) * m_row).intersected(part);
                if (to > from && !where.isEmpty()) {
                    copy(m_lit, where);
                }
            };
            light(0, shown.lamps);
            light(shown.top, shown.top + (shown.top > 0));
        }
    }

    if (!any && !m_hint.isEmpty()) {
        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        painter.setRenderHint(QPainter::Antialiasing);
        const Look &l = Theme::now();
        const QFont font = Theme::text(16);
        const QRect room = rect().adjusted(24, 0, -24, 0);
        QRect words = QFontMetrics(font).boundingRect(room, int(Qt::AlignCenter) | Qt::TextWordWrap, m_hint);
        words.adjust(-16, -9, 16, 9);
        Draw::round(painter, words, 8, l.well);
        painter.setFont(font);
        painter.setPen(l.mute);
        painter.drawText(room, int(Qt::AlignCenter) | Qt::TextWordWrap, m_hint);
    }
}

} // namespace sp
