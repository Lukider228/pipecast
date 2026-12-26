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

void VoiceWay::setListeners(const QStringList &names)
{
    m_listeners = names;
    m_heard.to(names.isEmpty() ? 0 : 1);
    update();
}

void VoiceWay::setStatus(VirtualMic::Status status)
{
    using Status = VirtualMic::Status;
    const bool first = m_status == Status::Unknown;
    m_status = status;
    const qreal voice = status == Status::Ready ? 1 : 0;
    const qreal sound = voice > 0 || status == Status::NoPassthrough ? 1 : 0;
    // What was so before anybody looked is simply there.
    first ? m_voice.jump(voice) : m_voice.to(voice);
    first ? m_sound.jump(sound) : m_sound.to(sound);
    update();
}

void VoiceWay::paintEvent(QPaintEvent *)
{
    using Status = VirtualMic::Status;
    const auto tr = [](const char *text) { return QCoreApplication::translate("sp::VoiceWay", text); };
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const Look &l = Theme::now();
    const bool known = m_status != Status::Unknown;
    const bool here = m_status == Status::Ready || m_status == Status::NoPassthrough;
    const bool heard = here && !m_listeners.isEmpty();

    const qreal gap = std::clamp(width() * 0.07, 24.0, 52.0);
    const qreal wide = (width() - gap * 2) / 3;
    const struct { Icon icon; QString name; QString what; bool logo; bool good; } stops[] = {
        {Icon::Mic, m_source, tr("your voice"), false, true},
        {Icon::Mic, QStringLiteral("Pipecast Microphone"), heard ? tr("chosen") : tr("choose it in Discord"), true, here},
        {Icon::Say, heard ? m_listeners.join(QStringLiteral(", ")) : tr("Discord, games"),
         heard ? tr("is listening") : tr("they hear you"), false, true},
    };
    for (int i = 0; i < 3; ++i) {
        const auto &stop = stops[i];
        const QRectF box(i * (wide + gap), 0, wide, height());
        Draw::round(painter, box, 8, l.tile);
        if (known && !stop.good) {
            Draw::outline(painter, box, 8, Theme::danger(), 2);
        } else if (i == 2 && here && m_heard.value() > 0) {
            Draw::outline(painter, box, 8, Theme::faded(l.air, m_heard.value()), 2);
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
        // Until the graph has been read there is nothing to say about the way.
        if (known) {
            Draw::way(painter, box.right() + 5, box.right() + gap - 5, height() / 2.0,
                      i == 0 ? m_voice.value() : m_sound.value());
        }
    }
}

} // namespace sp
