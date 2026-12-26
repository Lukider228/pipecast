#include "ui/KeyPrompt.h"

#include "ui/Controls.h"
#include "ui/Theme.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <QVariantAnimation>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace sp {

KeyPrompt::KeyPrompt(QWidget *over)
    : QWidget(over)
    , m_breath(new QVariantAnimation(this))
{
    setFocusPolicy(Qt::StrongFocus);
    m_cancel = new Button(tr("Cancel"), this, Button::Kind::Tile);
    connect(m_cancel, &QAbstractButton::clicked, this, &KeyPrompt::cancelled);
    m_clear = new Button(QString(), this, Button::Kind::Tile);
    m_cancel->setOnCard();
    m_clear->setOnCard();
    connect(m_clear, &QAbstractButton::clicked, this, &KeyPrompt::clearRequested);
    // Not by Tab: it is a key like any other, and may be the answer.
    m_cancel->setFocusPolicy(Qt::NoFocus);
    m_clear->setFocusPolicy(Qt::NoFocus);

    // Runs only while an answer is awaited, ten seconds at most.
    m_breath->setDuration(1500);
    m_breath->setStartValue(0.0);
    m_breath->setEndValue(1.0);
    m_breath->setLoopCount(-1);
    connect(m_breath, &QVariantAnimation::valueChanged, this, [this] { update(card()); });
    over->installEventFilter(this);
    hide();
}

void KeyPrompt::ask(const QString &what, const QString &now)
{
    m_what = what;
    m_now = now;
    m_pressed.clear();
    m_asking = true;
    m_clear->setText(tr("Take %1 away").arg(now));
    m_clear->setVisible(!now.isEmpty());
    setAttribute(Qt::WA_TransparentForMouseEvents, false);
    place();
    show();
    raise();
    setFocus(Qt::OtherFocusReason);
    m_down.jump(0);
    m_show.jump(0);
    m_show.to(1);
    if (Motion::speed() > 0) {
        m_breath->start();
    }
}

void KeyPrompt::answer(const QString &key)
{
    if (!m_asking) {
        return;
    }
    m_pressed = key;
    m_down.to(1);
    end(520); // long enough to read it
}

void KeyPrompt::dismiss()
{
    if (m_asking) {
        end(0);
    }
}

void KeyPrompt::end(int afterMs)
{
    m_asking = false;
    m_ended.start();
    m_breath->stop();
    setAttribute(Qt::WA_TransparentForMouseEvents, true); // the window is not to wait for it
    const int after = int(afterMs * std::min(1.0, Motion::speed()));
    QTimer::singleShot(after, this, [this] {
        if (!m_asking) {
            m_show.to(0);
        }
    });
    // It goes on holding the keyboard for as long as the press that ended it may
    // still be on its way.
    QTimer::singleShot(std::max(kAfter, after + 200), this, [this] {
        if (!m_asking) {
            const bool held = hasFocus();
            hide();
            if (held) {
                window()->setFocus();
            }
        }
    });
    update();
}

QRect KeyPrompt::card() const
{
    const int wide = std::min(420, width() - 24);
    const int tall = 268;
    return {(width() - wide) / 2, std::max(12, (height() - tall) / 2 - 20), wide, tall};
}

void KeyPrompt::place()
{
    setGeometry(parentWidget()->rect());
    const QRect box = card();
    int right = box.right() - 16;
    for (Button *button : {m_cancel, m_clear}) {
        if (button->isVisibleTo(this)) {
            button->resize(button->sizeHint());
            button->move(right - button->width() + 1, box.bottom() - 16 - button->height() + 1);
            right -= button->width() + 8;
        }
    }
}

bool KeyPrompt::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Resize && isVisible()) {
        place();
    }
    return QWidget::eventFilter(watched, event);
}

void KeyPrompt::mousePressEvent(QMouseEvent *event)
{
    if (!card().contains(event->pos())) {
        Q_EMIT cancelled(); // pressed beside it: not now, then
    }
}

void KeyPrompt::keyPressEvent(QKeyEvent *event)
{
    // Whatever it is, it is not for the window. The service tells which key it
    // was; only the way out is known here.
    if (m_asking && event->key() == Qt::Key_Escape) {
        Q_EMIT cancelled();
    }
    event->accept();
}

void KeyPrompt::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const Look &l = Theme::now();
    const qreal shown = m_show.value();
    painter.fillRect(rect(), QColor(0, 0, 0, int((l.dark ? 150 : 90) * shown)));
    m_cancel->setVisible(shown > 0.5 && m_asking);
    m_clear->setVisible(shown > 0.5 && m_asking && !m_now.isEmpty());

    const QRect box = card();
    painter.setOpacity(shown);
    painter.translate(box.center());
    const qreal grown = 0.94 + 0.06 * shown;
    painter.scale(grown, grown);
    painter.translate(-box.center());
    Draw::round(painter, box, 14, l.popup);
    Draw::outline(painter, box, 14, l.line);

    // The key itself, large, breathing while it waits and going down when it has
    // been pressed.
    const QString caption = m_pressed.isEmpty() ? (m_now.isEmpty() ? QStringLiteral("?") : m_now) : m_pressed;
    const QFont big = Theme::title(caption.size() > 6 ? 26 : 34, 700);
    const int wide = std::clamp(QFontMetrics(big).horizontalAdvance(caption) + 44, 84, box.width() - 60);
    const qreal breath = m_asking ? 0.5 - 0.5 * std::cos(m_breath->currentValue().toReal() * 2 * std::numbers::pi) : 0;
    const qreal down = m_down.value() * 5;
    const QRectF key(box.center().x() - wide / 2.0, box.top() + 30 + down, wide, 76);
    const bool done = !m_pressed.isEmpty();
    if (m_asking) {
        for (int ring = 3; ring >= 1; --ring) {
            const qreal out = ring * 5 * breath + ring;
            Draw::round(painter, key.adjusted(-out, -out, out, out + 6), 14 + out,
                        Theme::faded(l.accent, 0.10 * (0.4 + breath)));
        }
    }
    Draw::round(painter, key.adjusted(0, 6 - down, 0, 7 - down), 12,
                Theme::mix(done ? l.accent : l.tile, l.well, 0.55));
    Draw::round(painter, key, 12, done ? Theme::accentFill(key) : QBrush(l.tile));
    Draw::outline(painter, key, 12, done ? l.accent : Theme::mix(l.line, l.accent, m_asking ? 0.35 + 0.65 * breath : 0), 2);
    painter.setFont(big);
    painter.setPen(done ? l.ink : m_now.isEmpty() ? l.text : l.mute);
    painter.drawText(key, Qt::AlignCenter, caption);

    painter.setFont(Theme::title(22));
    painter.setPen(l.text);
    painter.drawText(QRect(box.left(), box.top() + 124, box.width(), 30), Qt::AlignCenter,
                     done ? tr("Done") : tr("Press a key"));
    const QFont small = Theme::text(16);
    painter.setFont(small);
    painter.setPen(l.mute);
    painter.drawText(QRect(box.left() + 20, box.top() + 154, box.width() - 40, 24), Qt::AlignCenter,
                     QFontMetrics(small).elidedText(m_what, Qt::ElideMiddle, box.width() - 40));

    // The way out, drawn as what one presses.
    if (m_asking) {
        const int y = box.bottom() - 16 - 31;
        const int cap = Draw::keyCapWidth(QStringLiteral("Esc"));
        Draw::keyCap(painter, box.left() + 20 + cap, y, QStringLiteral("Esc"), l.mute);
        const QFont words = Theme::text(15);
        const int left = box.left() + 20 + cap + 9;
        const int room = (m_clear->isVisibleTo(this) ? m_clear->x() : m_cancel->x()) - 10 - left;
        const QString way = tr("take it back");
        if (QFontMetrics(words).horizontalAdvance(way) <= room) {
            painter.setFont(words);
            painter.setPen(l.mute);
            painter.drawText(QRect(left, y, room, 23), Qt::AlignLeft | Qt::AlignVCenter, way);
        }
    }
}

} // namespace sp
