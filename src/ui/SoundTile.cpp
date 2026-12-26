#include "ui/SoundTile.h"

#include "ui/Controls.h"
#include "ui/Pictures.h"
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

constexpr int kBarStep = 3;
constexpr qreal kRadius = 7;

} // namespace

SoundTile::SoundTile(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_Hover);
    setMouseTracking(true);
    m_appear.jump(1);
    m_ripple.jump(1);
    m_pictureIn.jump(1);
    connect(&Pictures::shelf(), &Pictures::ready, this, [this](const QString &file) {
        if (file == m_item.imagePath) {
            const bool first = m_picture.isNull();
            fetchPicture();
            if (first && !m_picture.isNull()) {
                m_pictureIn.jump(0);
                m_pictureIn.to(1);
            }
        }
    });
}

void SoundTile::setItem(const GridItem &item)
{
    if (m_item.path != item.path) {
        m_wave.reset();
        m_bars.clear();
        m_grow.jump(0);
        m_playing = Playing::No;
        m_light.jump(0);
    }
    const bool picture = m_item.imagePath != item.imagePath;
    m_item = item;
    if (picture) {
        setImage(item.imagePath);
    }
    setAccessibleName(item.title);
    update();
}

void SoundTile::setKey(const QString &key) { if (m_item.key != key) { m_item.key = key; update(); } }
void SoundTile::setDuration(qint64 ms) { if (m_item.durationMs != ms) { m_item.durationMs = ms; update(); } }

void SoundTile::setImage(const QString &path)
{
    m_item.imagePath = path;
    m_picture = {};
    m_pictureIn.jump(1);
    fetchPicture();
}

/// Kept ready rather than looked up on every repaint: a tile is repainted at
/// every step of the wave. Until one of the right size has come, the old one does.
void SoundTile::fetchPicture()
{
    const QPixmap picture = Pictures::shelf().get(m_item.imagePath, (m_row ? QSize(30, 30) : size()) * devicePixelRatioF());
    if (!picture.isNull() || m_item.imagePath.isEmpty()) {
        m_picture = picture;
    }
    update();
}

void SoundTile::setWave(const WaveThumbPtr &wave)
{
    if (m_wave == wave) {
        return;
    }
    const bool first = !m_wave && wave;
    m_wave = wave;
    if (wave && m_item.durationMs <= 0) {
        m_item.durationMs = wave->durationMs;
    }
    rebuildBars();
    if (first) {
        m_grow.jump(0);
        m_grow.to(1);
    }
}

void SoundTile::setRow(bool row)
{
    if (m_row != row) {
        m_row = row;
        fetchPicture();
        rebuildBars();
    }
}

void SoundTile::setNameWidth(int px)
{
    if (m_nameWidth != px) {
        m_nameWidth = px;
        if (m_row) {
            rebuildBars();
        }
    }
}

void SoundTile::setCopies(int copies)
{
    if (m_copies != copies) {
        m_copies = copies;
        update();
    }
}

void SoundTile::setSelected(bool on)
{
    m_selected = on;
    m_ring.to(on ? 1 : 0);
}

void SoundTile::setDragging(bool on)
{
    m_dragging = on;
    m_lift.to(on ? 1 : 0);
}

void SoundTile::setPlaying(Playing playing, qreal progress)
{
    if (m_playing != playing) {
        m_playing = playing;
        if (playing != Playing::No) {
            m_lastPlaying = playing;
        }
        // Lighting up is quick, it answers a press. Going out takes its time:
        // it tells which one it was.
        m_light.to(playing == Playing::No ? 0 : 1, playing == Playing::No ? 320 : 260);
        m_progress = progress;
        update();
        return;
    }
    if (playing == Playing::No) {
        return;
    }
    // Only when a bar actually changes colour: this comes sixty times a
    // second, and most of the time there is nothing new to draw.
    const int bars = barCount();
    if (int(progress * bars) != int(m_progress * bars)) {
        update(waveRect().adjusted(-2, 0, 2, 0));
    }
    m_progress = progress;
}

void SoundTile::strike(const QPoint &from)
{
    m_origin = from;
    if (m_playing != Playing::No) {
        m_ripple.jump(0);
        m_ripple.to(1);
    }
}

void SoundTile::strikeKey()
{
    m_cap.jump(1);
    m_cap.to(0);
    strike(m_item.key.isEmpty() ? rect().center() : capRect().center());
}

void SoundTile::appear(int delayMs)
{
    if (Motion::speed() <= 0 || !isVisible()) {
        m_appear.jump(1);
        return;
    }
    m_appear.jump(0);
    QTimer::singleShot(delayMs, this, [this] { m_appear.to(1); });
}

// ---------------------------------------------------------------------------
// Geometry
// ---------------------------------------------------------------------------

QRect SoundTile::waveRect() const
{
    const QFontMetrics metrics(Theme::text(14));
    const int time = std::max(30, metrics.horizontalAdvance(formatDuration(m_item.durationMs)));
    if (m_row) {
        const int name = std::min(m_nameWidth, std::max(120, width() - kRowRest - 28 - 60));
        const int right = 12 + std::max(50, time) + 12 + 46;
        return QRect(14 + name + 14, (height() - 26) / 2, std::max(0, width() - 28 - name - right), 26);
    }
    return QRect(13, height() - 7 - 25, std::max(0, width() - 13 - 11 - time - 10), 25);
}

/// Where the key stands.
QRect SoundTile::capRect() const
{
    const int wide = m_item.key.isEmpty() ? 23 : Draw::keyCapWidth(Draw::shortKey(m_item.key));
    return m_row ? QRect(width() - 76 - wide, (height() - 23) / 2, wide, 23)
                 : QRect(width() - 11 - wide, 10, wide, 23);
}

/// How far a circle around this point has to grow to cover all of it.
qreal SoundTile::reachFrom(const QPointF &point) const
{
    const qreal x = std::max(point.x(), width() - point.x());
    const qreal y = std::max(point.y(), height() - point.y());
    return std::hypot(x, y);
}

int SoundTile::barCount() const { return std::max(1, waveRect().width() / kBarStep); }

/// The two buttons come up over the end of the wave and nothing else. They used
/// to take the place of the key, and it was gone just when one was looking at
/// that very sound to find out which key it has.
QRect SoundTile::toolRect(Tool tool) const
{
    if (m_row) {
        const QString key = Draw::shortKey(m_item.key);
        const int right = width() - 76 - std::max(28, key.isEmpty() ? 0 : Draw::keyCapWidth(key)) - 6;
        return QRect(right - 38 * (tool == Tool::Menu ? 1 : 2), 2, 38, 38);
    }
    return QRect(width() - 5 - 34 * (tool == Tool::Menu ? 1 : 2), height() - 5 - 32, 34, 32);
}

SoundTile::Tool SoundTile::toolAt(const QPoint &point) const
{
    if (toolRect(Tool::Listen).contains(point)) {
        return Tool::Listen;
    }
    return toolRect(Tool::Menu).contains(point) ? Tool::Menu : Tool::None;
}

void SoundTile::rebuildBars()
{
    m_bars.clear();
    if (m_wave) {
        const int count = barCount();
        m_bars.resize(size_t(count));
        const double per = double(WaveThumb::kBins) / count;
        for (int i = 0; i < count; ++i) {
            const int from = std::min(WaveThumb::kBins - 1, int(i * per));
            const int to = std::clamp(int(std::ceil((i + 1) * per)), from + 1, WaveThumb::kBins);
            uint8_t top = 0;
            for (int bin = from; bin < to; ++bin) {
                top = std::max(top, m_wave->level[size_t(bin)]);
            }
            m_bars[size_t(i)] = top / 255.0f;
            if (Theme::nuclear()) {
                // Six times louder does not fit, and it shows.
                m_bars[size_t(i)] = std::min(1.0f, m_bars[size_t(i)] * 6);
            }
        }
    }
    update();
}

void SoundTile::resizeEvent(QResizeEvent *)
{
    fetchPicture();
    rebuildBars();
}

void SoundTile::enterEvent(QEnterEvent *) { m_hover.to(1); }

void SoundTile::leaveEvent(QEvent *)
{
    m_hover.to(0);
    m_overTool = Tool::None;
    unsetCursor();
}

void SoundTile::mouseMoveEvent(QMouseEvent *event)
{
    const Tool over = toolAt(event->position().toPoint());
    if (over != m_overTool) {
        m_overTool = over;
        // The tile itself starts on a double click, so it keeps the arrow; the
        // hand means "one press is enough" and belongs to the buttons.
        if (over == Tool::None) {
            unsetCursor();
        } else {
            setCursor(Qt::PointingHandCursor);
        }
        setToolTip(over == Tool::Listen ? tr("Listen in your headphones only")
                   : over == Tool::Menu ? tr("Volume, key, name and the rest") : QString());
        update();
    }
    event->ignore(); // the grid follows drags
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------

void SoundTile::paintWave(QPainter &painter, const QColor &done, const QColor &left)
{
    const QRect box = waveRect();
    const qreal middle = box.top() + box.height() / 2.0;
    const int bars = barCount();
    const int played = m_playing == Playing::No ? -1 : int(m_progress * bars);
    const qreal step = qreal(box.width()) / bars;

    QPen pen(left, 1.9, Qt::SolidLine, Qt::FlatCap);
    painter.setPen(pen);
    bool ink = false;
    for (int i = 0; i < bars; ++i) {
        if ((i <= played) != ink) {
            ink = i <= played;
            pen.setColor(ink ? done : left);
            painter.setPen(pen);
        }
        const float level = i < int(m_bars.size()) ? m_bars[size_t(i)] : 0.0f;
        const qreal reach = std::max(0.9, level * m_grow.value() * (box.height() / 2.0 - 0.5));
        const qreal x = box.left() + (i + 0.5) * step;
        painter.drawLine(QPointF(x, middle - reach), QPointF(x, middle + reach));
    }
}

void SoundTile::paintCap(QPainter &painter, const QString &key, const QColor &ink)
{
    const qreal down = m_cap.value();
    const QRect cap = capRect();
    if (down > 0) {
        Draw::round(painter, QRectF(cap).translated(0, 2 * down), 5, Theme::faded(ink, 0.45 * down));
    }
    painter.save();
    painter.translate(0, 2 * down);
    Draw::keyCap(painter, cap.right() + 1, cap.top(), key, ink);
    painter.restore();
}

/// How long it is; or, while it is sounding several times over, how many.
void SoundTile::paintTime(QPainter &painter, const QRect &where, const QColor &ink, const QColor &lamp)
{
    if (m_copies < 2) {
        painter.setFont(Theme::text(14));
        painter.setPen(ink);
        painter.drawText(where, Qt::AlignRight | Qt::AlignVCenter, formatDuration(m_item.durationMs));
        return;
    }
    const QFont font = Theme::title(16, 700);
    const QString words = QStringLiteral("×%1").arg(m_copies);
    const int wide = QFontMetrics(font).horizontalAdvance(words) + 12;
    const QRectF pill(where.right() - wide + 1, where.center().y() - 10, wide, 21);
    Draw::round(painter, pill, 5, ink);
    painter.setFont(font);
    painter.setPen(lamp);
    painter.drawText(pill, Qt::AlignCenter, words);
}

/// The same square its category has in the sidebar. Returns the room it takes.
int SoundTile::paintMark(QPainter &painter, int left, int middle, const QColor &onLamp, qreal lit)
{
    if (m_item.hue >= 0) {
        Draw::round(painter, QRectF(left, middle - 5, 10, 10), 3, Theme::mix(Theme::hue(m_item.hue), onLamp, lit));
    }
    return markWidth();
}

void SoundTile::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    if (m_appear.value() < 1) {
        painter.setOpacity(m_appear.value());
        painter.translate(0, (1 - m_appear.value()) * 6);
    }

    const Look &l = Theme::now();
    const QRectF body = QRectF(rect());
    const qreal lit = m_light.value();
    const bool forMe = m_lastPlaying == Playing::ForMe;
    const QColor lamp = forMe ? l.own : l.accent;
    const QColor onLamp = forMe ? l.ownInk : l.ink;
    const auto light = [&](const Theme::Turn &turn = {}) {
        return forMe ? QBrush(turn ? turn(l.own) : l.own) : Theme::accentFill(body, turn);
    };
    // How much of a picture is to be seen; it comes in over the plain tile.
    const qreal art = m_row || m_picture.isNull() ? 0 : m_pictureIn.value();

    // --- the ground ---
    if (art > 0) {
        QPainterPath shape;
        shape.addRoundedRect(body, kRadius, kRadius);
        painter.save();
        painter.setClipPath(shape);
        if (art < 1) {
            painter.fillRect(body, l.tile);
            painter.setOpacity(painter.opacity() * art);
        }
        Pictures::paint(painter, body, m_picture);
        // The name is read over a picture nobody chose for the sake of its
        // lower left corner, and the time and the key at the right of it, be it
        // as white as snow.
        QLinearGradient shade(body.topLeft(), body.topRight());
        shade.setColorAt(0, QColor(0, 0, 0, 178));
        shade.setColorAt(1, QColor(0, 0, 0, 128));
        painter.fillRect(body, shade);
        painter.fillRect(body, Theme::faded(QColor(255, 255, 255, 26), m_hover.value()));
        if (lit > 0) {
            painter.fillRect(body, light([lit](const QColor &colour) { return Theme::faded(colour, lit * 0.92); }));
        }
        painter.restore();
    } else {
        const QColor idle = Theme::mix(l.tile, l.hover, std::max(m_hover.value(), m_lift.value()));
        if (m_light.isMoving() && m_light.target() > 0) {
            // Lighting up, it spreads from where it was struck.
            QPainterPath shape;
            shape.addRoundedRect(body, kRadius, kRadius);
            painter.save();
            painter.setClipPath(shape);
            painter.fillRect(body, idle);
            painter.setPen(Qt::NoPen);
            painter.setBrush(light());
            const qreal reach = reachFrom(m_origin) * lit;
            painter.drawEllipse(m_origin, reach, reach);
            painter.restore();
        } else {
            Draw::round(painter, body, kRadius, lit <= 0 ? QBrush(idle)
                : light([&](const QColor &colour) { return Theme::mix(idle, colour, lit); }));
        }
    }
    if (m_ripple.value() < 1 && lit > 0) {
        const qreal out = m_ripple.value();
        QPainterPath shape;
        shape.addRoundedRect(body, kRadius, kRadius);
        painter.save();
        painter.setClipPath(shape);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(Theme::faded(onLamp, 0.42 * (1 - out)), 3 + 9 * (1 - out)));
        painter.drawEllipse(m_origin, reachFrom(m_origin) * out, reachFrom(m_origin) * out);
        painter.restore();
    }
    if (m_ring.value() > 0 && lit < 1) {
        Draw::outline(painter, body, kRadius, Theme::faded(l.mute, m_ring.value() * (1 - lit)), 2);
    }

    const QColor plain = Theme::mix(l.text, Qt::white, art);
    const QColor ink = Theme::mix(plain, onLamp, lit);
    const QColor soft = Theme::mix(Theme::mix(l.mute, Qt::white, art), onLamp, lit);
    const QColor paint = Theme::mix(Theme::mix(l.wave, QColor(255, 255, 255, 225), art), onLamp, lit);
    const QColor rest = Theme::mix(paint, Theme::faded(onLamp, 0.36), lit);
    const qreal tools = m_dragging ? 0 : m_hover.value();
    const QString key = Draw::shortKey(m_item.key);

    // --- the words ---
    if (m_row) {
        int left = 14;
        if (hasImage()) {
            QPainterPath shape;
            shape.addRoundedRect(QRectF(7, 6, 30, 30), 4, 4);
            painter.save();
            painter.setClipPath(shape);
            if (!m_picture.isNull()) {
                painter.setOpacity(painter.opacity() * m_pictureIn.value());
                Pictures::paint(painter, QRectF(7, 6, 30, 30), m_picture);
            }
            painter.restore();
            left = 46;
        }
        left += paintMark(painter, left, height() / 2, onLamp, lit);
        const QFont font = Theme::title(18);
        painter.setFont(font);
        painter.setPen(ink);
        const QRect name(left, 0, waveRect().left() - 14 - left, height());
        painter.drawText(name, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                         QFontMetrics(font).elidedText(m_item.title, Qt::ElideRight, name.width()));
        paintTime(painter, QRect(width() - 72, 0, 60, height()), soft, lamp);
        if (!key.isEmpty()) {
            paintCap(painter, key, soft);
        }
    } else {
        const int cap = key.isEmpty() ? 0 : Draw::keyCapWidth(key) + 8;
        const int left = 13 + paintMark(painter, 13, 19, onLamp, lit);
        Draw::text(painter, QRect(left, 8, width() - left - 11 - cap, 44), m_item.title,
                   Theme::title(18), ink, 2);
        if (cap) {
            paintCap(painter, key, soft);
        }
        paintTime(painter, QRect(width() - 80 - 11, height() - 32, 80, 25), soft, lamp);
    }

    paintWave(painter, paint, rest);

    // --- the two buttons, while the mouse is here ---
    if (tools > 0) {
        painter.setOpacity(painter.opacity() * tools);
        const QRect both = toolRect(Tool::Listen).united(toolRect(Tool::Menu)).adjusted(-7, 0, 0, 0);
        const QColor under = art > 0 ? Theme::mix(QColor(0, 0, 0, 150), lamp, lit)
                                 : Theme::mix(l.hover, lamp, lit);
        Draw::round(painter, both, 6, under);
        for (const Tool tool : {Tool::Listen, Tool::Menu}) {
            const QRect where = toolRect(tool);
            if (m_overTool == tool) {
                Draw::round(painter, where, 6, art > 0 ? QColor(255, 255, 255, 50)
                                                   : Theme::faded(ink, 0.14));
            }
            const Icon icon = tool == Tool::Menu ? Icon::Dots
                            : m_playing == Playing::ForMe ? Icon::Stop : Icon::Ear;
            Icons::paint(painter, icon, QRectF(where.center().x() - 9, where.center().y() - 9, 20, 20), ink);
        }
    }
}

} // namespace sp
