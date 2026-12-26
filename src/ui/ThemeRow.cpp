#include "ui/ThemeRow.h"

#include "ui/Controls.h"
#include "ui/Icons.h"
#include "ui/Motion.h"
#include "ui/Theme.h"

#include <QAbstractButton>
#include <QCoreApplication>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>

namespace sp {
namespace {

/// A theme: its ground with its tiles on it, one of them playing.
class ThemeSwatch : public QAbstractButton {
public:
    ThemeSwatch(const Look &look, QWidget *parent) : QAbstractButton(parent), look(look)
    {
        setCheckable(true);
        setAutoExclusive(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setText(QCoreApplication::translate("Theme", look.name));
        setAccessibleName(text());
        // At once: the wave that spreads from here is the animation, and it shows
        // the window as it was at its very beginning.
        connect(this, &QAbstractButton::toggled, this, [this](bool on) { m_on.jump(on ? 1 : 0); });
    }
    QSize sizeHint() const override { return {64, 86}; }
    const Look &look;

protected:
    void enterEvent(QEnterEvent *event) override { m_hover.to(1); QAbstractButton::enterEvent(event); }
    void leaveEvent(QEvent *event) override { m_hover.to(0); QAbstractButton::leaveEvent(event); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Look &l = Theme::now();
        const QRectF whole(0, 0, 64, 64);
        const QRectF card = whole.adjusted(4, 4, -4, -4);
        QPainterPath shape;
        shape.addRoundedRect(card, 11, 11);
        painter.save();
        painter.setClipPath(shape);
        painter.fillRect(card, look.ground);
        painter.fillRect(QRectF(card.left(), card.top(), 15, card.height()), look.side);
        for (int i = 0; i < 4; ++i) {
            const QRectF tile(card.left() + 21 + i % 2 * 15, card.top() + 13 + i / 2 * 16, 12, 13);
            Draw::round(painter, tile, 3, i == 1 ? Theme::accentFill(look, tile) : QBrush(look.tile));
        }
        painter.restore();
        // On its own ground a card would have no edge at all.
        Draw::outline(painter, card, 11, Theme::faded(l.mute, 0.45 * (1 - m_on.value())), 1);
        const qreal ring = std::max(m_on.value(), m_hover.value() * 0.5);
        if (ring > 0) {
            Draw::outline(painter, whole, 14, Theme::faded(l.text, ring), 2);
        }
        if (m_on.value() > 0) {
            const QRectF badge(44, 0, 20, 20);
            painter.setOpacity(m_on.value());
            painter.setPen(QPen(l.ground, 2));
            painter.setBrush(Theme::accentFill(badge));
            painter.drawEllipse(badge.adjusted(1, 1, -1, -1));
            Icons::paint(painter, Icon::Check, QRectF(badge.left() + 3, badge.top() + 3, 14, 14), l.ink);
            painter.setOpacity(1);
        }
        const QFont font = Theme::text(14, isChecked() ? 600 : 400);
        painter.setFont(font);
        painter.setPen(Theme::mix(l.mute, l.text, std::max(m_on.value(), m_hover.value())));
        painter.drawText(QRect(-4, 66, width() + 8, 20), Qt::AlignCenter,
                         QFontMetrics(font).elidedText(text(), Qt::ElideRight, width() + 6));
        if (hasFocus()) {
            Draw::focus(painter, whole, 14);
        }
    }

private:
    Motion m_on{this, 160};
    Motion m_hover{this};
};

} // namespace

ThemeRow::ThemeRow(QWidget *parent)
    : Flow(6, parent)
{
    // Two lines of one length. Left to the width of the window, the last of the
    // dark ones used to stand in a line all by itself.
    const QList<Look> &looks = Theme::looks();
    QList<ThemeSwatch *> all;
    for (qsizetype i = 0; i < looks.size(); ++i) {
        if (i == (looks.size() + 1) / 2) {
            breakLine();
        }
        auto *swatch = new ThemeSwatch(looks.at(i), this);
        connect(swatch, &QAbstractButton::clicked, this, [this, swatch] {
            Q_EMIT chosen(QString::fromLatin1(swatch->look.id), swatch->mapToGlobal(QPoint(32, 32)));
        });
        add(swatch);
        all.append(swatch);
    }
    // There are two of these rows, and one of them does not know what has been
    // pressed in the other.
    const auto mark = [all] {
        for (ThemeSwatch *swatch : all) {
            if (Theme::currentId() == QLatin1String(swatch->look.id)) {
                swatch->setChecked(true);
            }
        }
    };
    mark();
    connect(Theme::notifier(), &Theme::Notifier::changed, this, mark);
}

} // namespace sp
