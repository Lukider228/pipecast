#include "ui/VoiceWay.h"

#include "ui/Controls.h"
#include "ui/Theme.h"

#include <QCoreApplication>
#include <QPainter>

namespace sp {

VoiceWay::VoiceWay(QWidget *parent)
    : QWidget(parent)
{
    setFixedHeight(92);
}

void VoiceWay::setSource(const QString &name) { m_source = name; update(); }
void VoiceWay::setStatus(VirtualMic::Status status) { m_status = status; update(); }

void VoiceWay::paintEvent(QPaintEvent *)
{
    using Status = VirtualMic::Status;
    const auto tr = [](const char *text) { return QCoreApplication::translate("sp::VoiceWay", text); };
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const Look &l = Theme::now();
    const bool known = m_status != Status::Unknown;
    const bool here = m_status == Status::Ready || m_status == Status::NoPassthrough;
    const bool voice = m_status == Status::Ready;

    const qreal gap = std::clamp(width() * 0.07, 24.0, 52.0);
    const qreal wide = (width() - gap * 2) / 3;
    const struct { Icon icon; QString name; QString what; bool logo; bool good; } stops[] = {
        {Icon::Mic, m_source, tr("your voice"), false, true},
        {Icon::Mic, QStringLiteral("Pipecast Microphone"), tr("choose it in Discord"), true, here},
        {Icon::Say, tr("Discord, games"), tr("they hear you"), false, true},
    };
    for (int i = 0; i < 3; ++i) {
        const auto &stop = stops[i];
        const QRectF box(i * (wide + gap), 0, wide, height());
        Draw::round(painter, box, 8, l.tile);
        if (known && !stop.good) {
            Draw::outline(painter, box, 8, Theme::danger(), 2);
        }
        const QRectF icon(box.center().x() - 13, 11, 26, 26);
        if (stop.logo) {
            Icons::logo(painter, icon);
        } else {
            Icons::paint(painter, stop.icon, icon, l.text);
        }
        const QRect words = box.adjusted(8, 41, -8, 0).toRect();
        const QFont name = Theme::title(16);
        painter.setFont(name);
        painter.setPen(l.text);
        painter.drawText(QRect(words.left(), words.top(), words.width(), 22), Qt::AlignCenter,
                         QFontMetrics(name).elidedText(stop.name, Qt::ElideRight, words.width()));
        const QFont what = Theme::text(13);
        painter.setFont(what);
        painter.setPen(l.mute);
        painter.drawText(QRect(words.left(), words.top() + 22, words.width(), 18), Qt::AlignCenter,
                         QFontMetrics(what).elidedText(stop.what, Qt::ElideRight, words.width()));
        if (i == 2) {
            break;
        }
        // The way on, and whether it is open.
        const bool open = i == 0 ? voice : here;
        const qreal y = height() / 2.0;
        const qreal from = box.right() + 5;
        const qreal to = box.right() + gap - 5;
        const QColor ink = !known ? l.groove : open ? l.air : Theme::danger();
        QPen pen(ink, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter.setPen(pen);
        if (open || !known) {
            painter.drawLine(QPointF(from, y), QPointF(to, y));
            painter.drawLine(QPointF(to - 6, y - 6), QPointF(to, y));
            painter.drawLine(QPointF(to - 6, y + 6), QPointF(to, y));
        } else {
            const qreal x = (from + to) / 2;
            painter.drawLine(QPointF(x - 6, y - 6), QPointF(x + 6, y + 6));
            painter.drawLine(QPointF(x - 6, y + 6), QPointF(x + 6, y - 6));
        }
    }
}

} // namespace sp
