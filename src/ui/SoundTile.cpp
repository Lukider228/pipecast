#include "ui/SoundTile.h"

#include "ui/Theme.h"

#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>

namespace sp {
namespace {

QColor blend(const QColor &from, const QColor &to, double amount)
{
    return QColor::fromRgbF(from.redF()   + (to.redF()   - from.redF())   * amount,
                            from.greenF() + (to.greenF() - from.greenF()) * amount,
                            from.blueF()  + (to.blueF()  - from.blueF())  * amount);
}

} // namespace

SoundTile::SoundTile(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_Hover, true);
    setCursor(Qt::PointingHandCursor);
}

void SoundTile::setData(const QString &path, const QString &title,
                        const QString &duration, bool hasCue)
{
    m_path = path;
    m_title = title;
    m_duration = duration;
    m_hasCue = hasCue;
    setToolTip(title);
    update();
}

void SoundTile::setDuration(const QString &duration)
{
    if (m_duration != duration) { m_duration = duration; update(); }
}

void SoundTile::setSquare(bool square)
{
    if (m_square != square) {
        m_square = square;
        update();
    }
}

void SoundTile::setImagePath(const QString &path)
{
    if (m_imagePath == path) {
        return;
    }
    m_imagePath = path;
    m_image = path.isEmpty() ? QPixmap() : QPixmap(path);
    update();
}

bool SoundTile::isShortcutArea(const QPoint &point) const
{
    // Only in the square style: in the row style there is nothing in that
    // place. The strip is the same one drawn in paintEvent — the bottom 15
    // pixels.
    return m_square && point.y() >= height() - 15;
}

void SoundTile::setShortcut(const QString &text)
{
    if (m_shortcut != text) { m_shortcut = text; update(); }
}

void SoundTile::setGainPercent(int percent)
{
    if (m_gain != percent) { m_gain = percent; update(); }
}

void SoundTile::setSelected(bool on)
{
    if (m_selected != on) { m_selected = on; update(); }
}

void SoundTile::setPlaying(bool on)
{
    if (m_playing != on) { m_playing = on; update(); }
}

void SoundTile::setDragging(bool on)
{
    if (m_dragging != on) {
        m_dragging = on;
        setCursor(on ? Qt::ClosedHandCursor
                     : (m_editMode ? Qt::OpenHandCursor : Qt::PointingHandCursor));
        update();
    }
}

void SoundTile::setEditMode(bool on)
{
    if (m_editMode != on) {
        m_editMode = on;
        setCursor(on ? Qt::OpenHandCursor : Qt::PointingHandCursor);
        update();
    }
}

void SoundTile::enterEvent(QEnterEvent *event)
{
    m_hovered = true;
    update();
    QWidget::enterEvent(event);
}

void SoundTile::leaveEvent(QEvent *event)
{
    m_hovered = false;
    update();
    QWidget::leaveEvent(event);
}

void SoundTile::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QPalette &pal = palette();
    const bool dark = pal.color(QPalette::Base).lightness() < 128;

    QRect body = rect();

    // A lifted tile is slightly larger and has a shadow — it has to read
    // as torn off the canvas rather than as one more in the row.
    if (m_dragging) {
        QColor shadow(0, 0, 0, 90);
        QPainterPath shadowPath;
        shadowPath.addRoundedRect(body.adjusted(2, 4, -2, 0), 9, 9);
        painter.fillPath(shadowPath, shadow);
        body = body.adjusted(0, -2, 0, -4);
    }

    const QColor idle = dark ? blend(pal.color(QPalette::Base), Qt::white, 0.09)
                             : blend(pal.color(QPalette::Base), Qt::black, 0.05);

    QColor background = idle;
    if (m_playing) {
        background = kAccentColor();
    } else if (m_dragging) {
        background = blend(idle, kAccentColor(), 0.65);
    } else if (m_selected) {
        background = blend(idle, kAccentColor(), 0.75);
    } else if (m_hovered) {
        background = blend(idle, kAccentColor(), 0.45);
    }

    QPainterPath shape;
    shape.addRoundedRect(body, 8, 8);

    // In the square style the card is not filled: there the canvas itself
    // serves as the background, and the state is shown by the outline
    // around the picture.
    if (!m_square) {
        painter.fillPath(shape, background);
    }

    if (!m_square) {
        if (m_hovered && !m_playing && !m_dragging) {
            painter.setPen(QPen(blend(kAccentColor(), Qt::white, 0.25), 1));
            painter.drawPath(shape);
        }
        if (m_editMode && !m_dragging) {
            painter.setPen(QPen(blend(kAccentColor(), Qt::white, 0.45), 1, Qt::DashLine));
            painter.drawPath(shape);
        }
    }

    // Whatever is playing gets a bright strip on the left — visible out
    // of the corner of your eye.
    if (m_playing) {
        QPainterPath bar;
        bar.addRoundedRect(QRectF(body.left(), body.top(), 4, body.height()), 2, 2);
        painter.fillPath(bar, QColor(0xFF, 0xC4, 0x4D));
    }

    const QColor textColor = (m_playing || m_selected || m_dragging)
        ? QColor(Qt::white)
        : pal.color(QPalette::Text);

    // --- the square style --------------------------------------------------
    //
    // Built like the pads on things such as Voicemod: the picture as a
    // block of its own on top, the name under it, and the key lower still.
    // The name used to lie ON TOP OF the picture, and the two fought over
    // one place: the caption got in the way of seeing the image, and the
    // image got in the way of reading the caption.
    //
    // The card under all this is not filled: the canvas serves as the
    // background, and the state is shown by the outline around the
    // picture. That way the tile looks like the picture itself rather than
    // a button with a picture inside it.
    if (m_square) {
        const int side = qMin(body.width() - 20, body.height() - 42);
        const QRect art((body.width() - side) / 2, body.top() + 6, side, side);

        QPainterPath artShape;
        artShape.addRoundedRect(art, 10, 10);

        if (!m_image.isNull()) {
            painter.save();
            painter.setClipPath(artShape);
            // Filled with cropping: pictures come in any proportions,
            // and the space for them is square.
            const QPixmap scaled = m_image.scaled(art.size(), Qt::KeepAspectRatioByExpanding,
                                                  Qt::SmoothTransformation);
            painter.drawPixmap(art.center() - QPoint(scaled.width() / 2, scaled.height() / 2),
                               scaled);
            painter.restore();
        } else {
            // No picture — a fill and a large first letter. An empty
            // rectangle would read as one that failed to load.
            painter.fillPath(artShape, idle);

            QFont huge = font();
            huge.setPointSizeF(huge.pointSizeF() * 2.2);
            huge.setBold(true);
            painter.setFont(huge);

            QColor letter = pal.color(QPalette::Text);
            letter.setAlphaF(0.35f);
            painter.setPen(letter);
            painter.drawText(art, Qt::AlignCenter, m_title.left(1).toUpper());
        }

        // The state is an outline around the picture rather than a fill
        // of the whole tile.
        QColor ring;
        if (m_playing)       ring = kAccentColor();
        else if (m_dragging) ring = blend(kAccentColor(), Qt::white, 0.3);
        else if (m_selected) ring = kAccentColor();
        else if (m_hovered)  ring = blend(kAccentColor(), pal.color(QPalette::Base), 0.45);

        if (ring.isValid()) {
            painter.setPen(QPen(ring, m_playing ? 3 : 2));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(art.adjusted(1, 1, -1, -1), 9, 9);
        }

        // The cue point's flag sits in a corner of the picture, like a
        // marker.
        if (m_hasCue) {
            painter.setPen(QColor(0xFF, 0xC4, 0x4D));
            painter.drawText(art.adjusted(6, 4, 0, 0), Qt::AlignLeft | Qt::AlignTop,
                             QStringLiteral("⚑"));
        }

        // --- the name ---
        QFont nameFont = font();
        nameFont.setPointSizeF(nameFont.pointSizeF() * 0.9);
        painter.setFont(nameFont);
        painter.setPen(pal.color(QPalette::Text));

        const QRect nameRect(body.left() + 3, art.bottom() + 5, body.width() - 6, 16);
        painter.drawText(nameRect, Qt::AlignHCenter | Qt::AlignVCenter,
                         QFontMetrics(nameFont).elidedText(m_title, Qt::ElideRight,
                                                           nameRect.width()));

        // --- the key ---
        //
        // When there is none, we invite you to assign one — as in
        // Voicemod. An empty line in that place would look merely empty,
        // whereas this way it is visible that it can be pressed.
        QFont keyFont = font();
        keyFont.setPointSizeF(keyFont.pointSizeF() * 0.8);
        painter.setFont(keyFont);

        QColor keyColor = m_shortcut.isEmpty() ? pal.color(QPalette::Text)
                                               : kAccentColor();
        keyColor.setAlphaF(m_shortcut.isEmpty() ? 0.45f : 0.95f);
        painter.setPen(keyColor);

        painter.drawText(QRect(body.left() + 3, nameRect.bottom() + 1, body.width() - 6, 14),
                         Qt::AlignHCenter | Qt::AlignVCenter,
                         m_shortcut.isEmpty() ? tr("key") : m_shortcut);
        return;
    }

    // --- the text ----------------------------------------------------------
    //
    // Two lines, not one. The name and the markers used to share a single
    // line and fight over it: with three markers to the right of "Ship
    // siren" what was left was "Ship sir…". Now the name takes the full
    // width and the markers move below it, crowding nobody. The tile's
    // height is unchanged — 44 pixels is plenty for two lines.

    QFont badgeFont = font();
    badgeFont.setPointSizeF(badgeFont.pointSizeF() * 0.85);
    const QFontMetrics badgeMetrics(badgeFont);

    const int titleHeight = QFontMetrics(font()).height();
    const int badgeHeight = badgeMetrics.height();
    const int spacing     = 1;
    const int block       = titleHeight + spacing + badgeHeight;
    const int top         = body.top() + (body.height() - block) / 2;

    QRect titleRect(body.left() + 12, top, body.width() - 20, titleHeight);
    const QRect badgeRect(body.left() + 12, top + titleHeight + spacing,
                          body.width() - 22, badgeHeight);

    // --- the name ---
    painter.setFont(font());
    if (m_hasCue) {
        painter.setPen(QColor(0xFF, 0xC4, 0x4D));
        painter.drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("⚑"));
        titleRect.adjust(16, 0, 0, 0);
    }

    painter.setPen(textColor);
    painter.drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter,
                     QFontMetrics(font()).elidedText(m_title, Qt::ElideRight,
                                                     titleRect.width()));

    // --- the markers ---
    // The key on the left, the volume and the duration on the right.
    painter.setFont(badgeFont);
    int used = 0;

    if (!m_duration.isEmpty()) {
        QColor color = textColor;
        color.setAlphaF(0.65f);
        painter.setPen(color);
        painter.drawText(badgeRect, Qt::AlignRight | Qt::AlignVCenter, m_duration);
        used += badgeMetrics.horizontalAdvance(m_duration) + 8;
    }

    // A sound's own volume is written only when it differs from the usual
    // — otherwise "100 %" would stand on every tile.
    if (m_gain != 100) {
        const QString gainText = QStringLiteral("%1%").arg(m_gain);
        QColor color = (m_gain > 100) ? QColor(0xF3, 0x9C, 0x12) : textColor;
        color.setAlphaF(0.85f);
        painter.setPen(color);
        painter.drawText(badgeRect.adjusted(0, 0, -used, 0),
                         Qt::AlignRight | Qt::AlignVCenter, gainText);
    }

    // The key goes by the left edge, under the name, rather than into the
    // heap on the right.
    //
    // It answers a different question from the volume and the duration:
    // those describe the sound itself, while the key says what starts it.
    // Set apart at opposite edges, the line reads as two short glances
    // instead of one long one.
    if (!m_shortcut.isEmpty()) {
        QColor color = textColor;
        color.setAlphaF(0.65f);
        painter.setPen(color);
        painter.drawText(badgeRect, Qt::AlignLeft | Qt::AlignVCenter, m_shortcut);
    }
}

} // namespace sp
