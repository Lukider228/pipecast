#include "ui/SourceCard.h"

#include "ui/Theme.h"

#include <QFontMetrics>
#include <QMouseEvent>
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

/// The width of the switch on the right.
constexpr int kSwitchWidth  = 46;
constexpr int kSwitchHeight = 22;

const QColor kOnAir{0x2E, 0xCC, 0x71};

} // namespace

SourceCard::SourceCard(const QString &key, QWidget *parent)
    : QWidget(parent)
    , m_key(key)
    , m_label(key)
{
    setCursor(Qt::PointingHandCursor);
    setMinimumHeight(42);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void SourceCard::setLabel(const QString &label)
{
    if (m_label != label) { m_label = label; update(); }
}

void SourceCard::setStreams(int streams)
{
    if (m_streams != streams) { m_streams = streams; update(); }
}

void SourceCard::setOnAir(bool onAir)
{
    if (m_onAir != onAir) { m_onAir = onAir; update(); }
}

void SourceCard::setLive(bool live)
{
    if (m_live != live) { m_live = live; update(); }
}

void SourceCard::enterEvent(QEnterEvent *event)
{
    m_hovered = true;
    update();
    QWidget::enterEvent(event);
}

void SourceCard::leaveEvent(QEvent *event)
{
    m_hovered = false;
    update();
    QWidget::leaveEvent(event);
}

QRect SourceCard::switchRect() const
{
    return QRect(width() - kSwitchWidth - 12,
                 (height() - kSwitchHeight) / 2,
                 kSwitchWidth, kSwitchHeight);
}

void SourceCard::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton || !rect().contains(event->position().toPoint())) {
        QWidget::mouseReleaseEvent(event);
        return;
    }

    // The whole card is clickable, not just the switch: aiming for a
    // small element in a list is awkward.
    m_onAir = !m_onAir;
    update();
    Q_EMIT toggled(m_key, m_onAir);
}

void SourceCard::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const QPalette &pal = palette();
    const bool dark = pal.color(QPalette::Base).lightness() < 128;

    const QColor idle = dark ? blend(pal.color(QPalette::Base), Qt::white, 0.07)
                             : blend(pal.color(QPalette::Base), Qt::black, 0.04);

    QColor background = m_hovered ? blend(idle, kAccentColor(), 0.22) : idle;

    QPainterPath shape;
    shape.addRoundedRect(rect().adjusted(0, 0, -1, -1), 8, 8);
    painter.fillPath(shape, background);

    // --- the name ----------------------------------------------------------
    const QRect textRect = rect().adjusted(12, 0, -kSwitchWidth - 24, 0);

    QColor textColor = pal.color(QPalette::Text);
    if (!m_onAir) {
        textColor.setAlphaF(0.5f); // a source that is off is noticeably dimmer
    }

    QString title = m_label;
    if (m_streams > 1) {
        title += QStringLiteral("  ·  %1").arg(m_streams);
    }

    painter.setPen(textColor);
    painter.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter,
                     QFontMetrics(font()).elidedText(title, Qt::ElideRight, textRect.width()));

    // --- the switch --------------------------------------------------------
    const QRect track = switchRect();

    QColor trackColor = m_onAir ? (m_live ? kOnAir : blend(kOnAir, idle, 0.55))
                                : pal.color(QPalette::Mid);
    QPainterPath trackPath;
    trackPath.addRoundedRect(track, track.height() / 2.0, track.height() / 2.0);
    painter.fillPath(trackPath, trackColor);

    const int knobSize = track.height() - 6;
    const int knobX = m_onAir ? track.right() - knobSize - 3 : track.left() + 3;

    painter.setBrush(Qt::white);
    painter.setPen(Qt::NoPen);
    painter.drawEllipse(QRect(knobX, track.top() + 3, knobSize, knobSize));
}

} // namespace sp
