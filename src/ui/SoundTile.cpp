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

    // Поднятая плитка чуть больше и с тенью — она должна читаться как
    // оторванная от полотна, а не как ещё одна в ряду.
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
    painter.fillPath(shape, background);

    if (m_hovered && !m_playing && !m_dragging) {
        painter.setPen(QPen(blend(kAccentColor(), Qt::white, 0.25), 1));
        painter.drawPath(shape);
    }
    if (m_editMode && !m_dragging) {
        painter.setPen(QPen(blend(kAccentColor(), Qt::white, 0.45), 1, Qt::DashLine));
        painter.drawPath(shape);
    }

    // Играющий получает яркую полосу слева — её видно боковым зрением.
    if (m_playing) {
        QPainterPath bar;
        bar.addRoundedRect(QRectF(body.left(), body.top(), 4, body.height()), 2, 2);
        painter.fillPath(bar, QColor(0xFF, 0xC4, 0x4D));
    }

    // --- текст -------------------------------------------------------------
    //
    // Две строки, а не одна. Раньше название и подписи делили одну строку
    // и дрались за неё: с тремя пометками справа от «Сирена корабля»
    // оставалось «Сирена кор…». Теперь название занимает всю ширину, а
    // пометки уходят под него и никого не теснят. Высота плитки прежняя —
    // 44 пикселя на две строки хватает с запасом.
    const QColor textColor = (m_playing || m_selected || m_dragging)
        ? QColor(Qt::white)
        : pal.color(QPalette::Text);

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

    // --- название ---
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

    // --- пометки ---
    // Слева клавиша, справа громкость и длительность.
    painter.setFont(badgeFont);
    int used = 0;

    if (!m_duration.isEmpty()) {
        QColor color = textColor;
        color.setAlphaF(0.65f);
        painter.setPen(color);
        painter.drawText(badgeRect, Qt::AlignRight | Qt::AlignVCenter, m_duration);
        used += badgeMetrics.horizontalAdvance(m_duration) + 8;
    }

    // Своя громкость подписывается только если отличается от обычной —
    // иначе «100 %» стояло бы на каждой плитке.
    if (m_gain != 100) {
        const QString gainText = QStringLiteral("%1%").arg(m_gain);
        QColor color = (m_gain > 100) ? QColor(0xF3, 0x9C, 0x12) : textColor;
        color.setAlphaF(0.85f);
        painter.setPen(color);
        painter.drawText(badgeRect.adjusted(0, 0, -used, 0),
                         Qt::AlignRight | Qt::AlignVCenter, gainText);
    }

    // Клавиша — у левого края, под названием, а не в общей куче справа.
    //
    // Она отвечает на другой вопрос, чем громкость и длительность: те
    // описывают сам звук, а клавиша говорит, чем его запускают. Разнесены
    // по разным краям — и строка читается двумя короткими взглядами
    // вместо одного длинного.
    if (!m_shortcut.isEmpty()) {
        QColor color = textColor;
        color.setAlphaF(0.65f);
        painter.setPen(color);
        painter.drawText(badgeRect, Qt::AlignLeft | Qt::AlignVCenter, m_shortcut);
    }
}

} // namespace sp
