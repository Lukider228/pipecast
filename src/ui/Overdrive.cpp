#include "ui/Overdrive.h"
#include "ui/Frames.h"

#include "ui/Controls.h"
#include "ui/Theme.h"

#include <QEvent>
#include <QPainter>

#include <algorithm>
#include <cmath>

namespace sp {

// ---------------------------------------------------------------------------
// HazardTape
// ---------------------------------------------------------------------------

HazardTape::HazardTape(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("hazard"));
    setAttribute(Qt::WA_OpaquePaintEvent);
    setFixedHeight(kHeight);
    m_off = new Button(tr("Switch it off"), this, Button::Kind::Solid);
    m_off->setHeight(30);
    m_off->setPixelSize(15);
    connect(m_off, &QAbstractButton::clicked, this, &HazardTape::offRequested);
    hide();
}

void HazardTape::advance(qreal level)
{
    m_phase = std::fmod(m_phase + (0.4 + level * 2.6) * Frames::sixtieths(), 56.0);
    update();
}

void HazardTape::resizeEvent(QResizeEvent *)
{
    m_off->resize(m_off->sizeHint());
    m_off->move(width() - m_off->width() - 12, (height() - m_off->height()) / 2);
}

void HazardTape::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const Look &l = Theme::now();
    painter.fillRect(rect(), l.well);

    painter.setPen(Qt::NoPen);
    painter.setBrush(l.accent);
    for (qreal x = m_phase - 56 - height(); x < width(); x += 56) {
        const QPointF stripe[] = {{x + height(), 0}, {x + height() + 28, 0}, {x + 28, height() + 0.0}, {x, height() + 0.0}};
        painter.drawConvexPolygon(stripe, 4);
    }

    // The words stand on a plate: stripes are for noticing, not for reading.
    const QFont font = Theme::title(19, 700);
    const int end = m_off->x() - 10;
    const int room = end - 30; // some stripes have to be left at the side
    QString words;
    int wide = 0;
    for (const QString &version : {tr("×6: everything is six times louder"),
                                   tr("Six times louder"), QStringLiteral("×6")}) {
        words = version;
        wide = QFontMetrics(font).horizontalAdvance(version) + 72;
        if (wide <= room) {
            break;
        }
    }
    // In the middle of the window, or as near to it as the button lets it.
    const QRectF plate(std::min((width() - wide) / 2, end - wide), 0, wide, height());
    painter.setBrush(l.well);
    painter.drawRect(plate);
    painter.drawRect(QRectF(m_off->x() - 10, 0, width() - m_off->x() + 10, height()));
    Icons::paint(painter, Icon::Nuke, QRectF(plate.left() + 14, (height() - 26) / 2, 26, 26), l.accent);
    painter.setFont(font);
    painter.setPen(l.accent);
    painter.drawText(plate.adjusted(50, 0, -8, 0), Qt::AlignLeft | Qt::AlignVCenter, words);
}

// ---------------------------------------------------------------------------
// Glow
// ---------------------------------------------------------------------------

Glow::Glow(Edge edge, QWidget *over)
    : QWidget(over)
    , m_edge(edge)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    over->installEventFilter(this);
    hide();
}

void Glow::place()
{
    const int wide = 46;
    setGeometry(m_edge == Edge::Left ? 0 : parentWidget()->width() - wide, 0, wide, parentWidget()->height());
    raise();
}

void Glow::setLevel(qreal level)
{
    // It flares up at once and dies down slowly, as fire does.
    const qreal next = std::max(level, m_level * std::pow(0.9, Frames::sixtieths()));
    if (std::abs(next - m_level) < 0.01 && next > 0.01) {
        return;
    }
    m_level = next < 0.02 ? 0 : next;
    if (m_level > 0 && !isVisible()) {
        place();
        show();
    } else if (m_level <= 0) {
        hide();
    }
    update();
}

void Glow::putOut()
{
    m_level = 0;
    hide();
}

bool Glow::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Resize && isVisible()) {
        place();
    }
    return QWidget::eventFilter(watched, event);
}

void Glow::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    QLinearGradient fire(m_edge == Edge::Left ? 0 : width(), 0, m_edge == Edge::Left ? width() : 0, 0);
    fire.setColorAt(0, QColor(0xFF, 0xD2, 0x3A, int(230 * m_level)));
    fire.setColorAt(0.25, QColor(0xFF, 0x5A, 0x1F, int(170 * m_level)));
    fire.setColorAt(1, QColor(0xFF, 0x20, 0x10, 0));
    painter.fillRect(rect(), fire);
}

} // namespace sp
