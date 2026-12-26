#include "ui/Controls.h"

#include "ui/Theme.h"

#include <KConfigGroup>
#include <KSharedConfig>

#include <QScrollBar>
#include <QAbstractScrollArea>
#include <QAbstractItemView>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QTextLayout>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace sp {

qreal Motion::speed()
{
    // Zero is taken at its word. Anything else only so far: the factor is set
    // with windows in mind, which travel for a quarter of a second across the
    // whole screen. Ours take half of that to begin with, and cut to a quarter
    // once more they would last two frames, which is a jump, and a jump is what
    // they are there to prevent.
    static const qreal factor = [] {
        const qreal asked =
            KConfigGroup(KSharedConfig::openConfig(QStringLiteral("kdeglobals")), "KDE")
                .readEntry("AnimationDurationFactor", 1.0);
        return asked <= 0 ? 0.0 : std::clamp(asked, 0.7, 2.0);
    }();
    return factor;
}

QSet<Motion *> &Motion::running()
{
    static QSet<Motion *> all;
    return all;
}

void Motion::settleAll()
{
    const QSet<Motion *> moving = running(); // a copy: each takes itself out
    for (Motion *motion : moving) {
        motion->jump(motion->m_target);
    }
}

// ---------------------------------------------------------------------------
// Shared drawing
// ---------------------------------------------------------------------------

void Draw::round(QPainter &painter, const QRectF &rect, qreal radius, const QColor &fill)
{
    if (fill.alpha() != 0) {
        round(painter, rect, radius, QBrush(fill));
    }
}

void Draw::round(QPainter &painter, const QRectF &rect, qreal radius, const QBrush &fill)
{
    painter.setPen(Qt::NoPen);
    painter.setBrush(fill);
    painter.drawRoundedRect(rect, radius, radius);
}

void Draw::outline(QPainter &painter, const QRectF &rect, qreal radius, const QColor &color,
                   qreal width)
{
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(color, width));
    const qreal in = width / 2;
    painter.drawRoundedRect(rect.adjusted(in, in, -in, -in), radius - in, radius - in);
}

void Draw::focus(QPainter &painter, const QRectF &rect, qreal radius)
{
    outline(painter, rect, radius, Theme::now().text, 2);
}

int Draw::text(QPainter &painter, const QRect &rect, const QString &text, const QFont &font,
               const QColor &color, int lines)
{
    const QFontMetrics metrics(font);
    painter.setFont(font);
    painter.setPen(color);

    const int step = metrics.height() - std::max(0, metrics.leading()) - metrics.descent() / 3;
    if (lines <= 1) {
        painter.drawText(QRect(rect.left(), rect.top(), rect.width(), step),
                         Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                         metrics.elidedText(text, Qt::ElideRight, rect.width()));
        return step;
    }

    QTextLayout layout(text, font);
    QTextOption option;
    // Names are often file names: "my_sound_final_final2" has no spaces to
    // break at.
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    layout.beginLayout();
    int y = 0;
    for (int line = 0; line < lines; ++line) {
        QTextLine piece = layout.createLine();
        if (!piece.isValid()) {
            break;
        }
        piece.setLineWidth(rect.width());
        const bool last = line == lines - 1;
        QString words = text.mid(piece.textStart(), piece.textLength());
        if (last && piece.textStart() + piece.textLength() < text.size()) {
            words = metrics.elidedText(text.mid(piece.textStart()), Qt::ElideRight, rect.width());
        }
        painter.drawText(QRect(rect.left(), rect.top() + y, rect.width(), step),
                         Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, words.trimmed());
        y += step;
    }
    layout.endLayout();
    return y;
}

QString Draw::shortKey(const QString &key)
{
    static const QString prefix = QStringLiteral("Num ");
    return key.startsWith(prefix) && key.size() == prefix.size() + 1 ? key.mid(prefix.size()) : key;
}

int Draw::keyCapWidth(const QString &key)
{
    return std::max(23, QFontMetrics(Theme::title(15)).horizontalAdvance(key) + 13);
}

int Draw::keyCap(QPainter &painter, int right, int top, const QString &key, const QColor &color)
{
    const int width = keyCapWidth(key);
    const QRectF cap(right - width, top, width, 23);
    outline(painter, cap, 5, color);
    // The thick lower edge is what makes it a key rather than a frame.
    painter.setPen(QPen(color, 2.4, Qt::SolidLine, Qt::RoundCap));
    painter.drawLine(QPointF(cap.left() + 4, cap.bottom() - 1.6),
                     QPointF(cap.right() - 4, cap.bottom() - 1.6));
    painter.setFont(Theme::title(15));
    painter.setPen(color);
    painter.drawText(cap.adjusted(0, -1, 0, -2), Qt::AlignCenter, key);
    return width;
}

void Draw::way(QPainter &painter, qreal from, qreal to, qreal y, qreal open)
{
    const auto line = [&painter, y](const QColor &ink, qreal x1, qreal y1, qreal x2, qreal y2) {
        painter.setPen(QPen(ink, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawLine(QPointF(x1, y + y1), QPointF(x2, y + y2));
    };
    if (open > 0) {
        const QColor ink = Theme::now().air;
        const qreal tip = from + (to - from) * open;
        line(ink, from, 0, tip, 0);
        line(ink, tip - 6, -6, tip, 0);
        line(ink, tip - 6, 6, tip, 0);
    }
    if (open < 1) {
        const QColor ink = Theme::faded(Theme::danger(), 1 - open);
        const qreal x = (from + to) / 2;
        line(ink, x - 6, -6, x + 6, 6);
        line(ink, x - 6, 6, x + 6, -6);
    }
}

namespace {
QFont bigKeyFont(const QString &caption) { return Theme::title(caption.size() > 6 ? 26 : 34, 700); }
} // namespace

int Draw::bigKeyWidth(const QString &caption, int room)
{
    return std::clamp(QFontMetrics(bigKeyFont(caption)).horizontalAdvance(caption) + 44, 84, std::max(84, room));
}

void Draw::bigKey(QPainter &painter, const QRectF &key, const QString &caption, qreal down, qreal lit,
                  const QColor &edge, const QColor &ink)
{
    const Look &l = Theme::now();
    const qreal gone = down * 5;
    const QRectF top = key.translated(0, gone);
    round(painter, top.adjusted(0, 6 - gone, 0, 7 - gone), 12, Theme::mix(Theme::mix(l.tile, l.accent, lit), l.well, 0.55));
    round(painter, top, 12, l.tile);
    if (lit > 0) {
        round(painter, top, 12, Theme::accentFill(top, [lit](const QColor &colour) { return Theme::faded(colour, lit); }));
    }
    outline(painter, top, 12, Theme::mix(edge, l.accent, lit), 2);
    const QFont font = bigKeyFont(caption);
    painter.setFont(font);
    // It changes quickly: half way between light and dark it would be grey on gold.
    painter.setPen(Theme::mix(ink, l.ink, std::clamp((lit - 0.45) / 0.2, 0.0, 1.0)));
    painter.drawText(top, Qt::AlignCenter, QFontMetrics(font).elidedText(caption, Qt::ElideMiddle, int(top.width()) - 12));
}

namespace {

bool fromKeyboard(const QFocusEvent *event)
{
    return event->reason() == Qt::TabFocusReason || event->reason() == Qt::BacktabFocusReason;
}

} // namespace

// ---------------------------------------------------------------------------
// Button
// ---------------------------------------------------------------------------

Button::Button(const QString &text, QWidget *parent, Kind kind)
    : QAbstractButton(parent)
    , m_kind(kind)
{
    setText(text);
    init();
}

Button::Button(Icon icon, const QString &tip, QWidget *parent, Kind kind)
    : QAbstractButton(parent)
    , m_kind(kind)
    , m_icon(icon)
{
    setToolTip(tip);
    setAccessibleName(tip);
    init();
}

void Button::init()
{
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    connect(this, &QAbstractButton::pressed, this, [this] { m_press.to(1, 40); });
    connect(this, &QAbstractButton::released, this, [this] { m_press.to(0); });
    connect(this, &QAbstractButton::toggled, this, [this](bool on) { m_on.to(on ? 1 : 0); });
}

void Button::setKind(Kind kind)
{
    if (m_kind != kind) {
        m_kind = kind;
        update();
    }
}

void Button::setIcon(Icon icon)
{
    if (m_icon != icon) {
        m_icon = icon;
        updateGeometry();
        update();
    }
}

void Button::setHeight(int px) { m_height = px; updateGeometry(); }
void Button::setPixelSize(int px) { m_px = px; updateGeometry(); }

void Button::setOnCard()
{
    m_onCard = true;
    update();
}

void Button::setCheckedColors(const std::function<QColor()> &fill,
                              const std::function<QColor()> &ink)
{
    m_onFill = fill;
    m_onInk = ink;
}

QSize Button::sizeHint() const
{
    if (text().isEmpty()) {
        return {m_height, m_height};
    }
    const bool heavy = m_kind == Kind::Solid || m_kind == Kind::Air || m_kind == Kind::Danger;
    const int width = QFontMetrics(Theme::text(m_px, heavy ? 600 : 500)).horizontalAdvance(text());
    return {width + (m_icon ? 28 : 0) + 32, m_height};
}

void Button::enterEvent(QEnterEvent *event) { m_hover.to(1); QAbstractButton::enterEvent(event); }
void Button::leaveEvent(QEvent *event) { m_hover.to(0); QAbstractButton::leaveEvent(event); }
void Button::focusInEvent(QFocusEvent *e) { m_ring = fromKeyboard(e); QAbstractButton::focusInEvent(e); }
void Button::focusOutEvent(QFocusEvent *e) { m_ring = false; QAbstractButton::focusOutEvent(e); }

void Button::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::EnabledChange) {
        setCursor(isEnabled() ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }
    QAbstractButton::changeEvent(event);
}

void Button::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const Look &l = Theme::now();

    QColor fill;
    QColor ink = l.text;
    int weight = 500;
    switch (m_kind) {
    case Kind::Quiet:
        fill = Theme::faded(m_onCard ? l.hover : l.tile, m_hover.value());
        ink = Theme::mix(l.mute, l.text, m_hover.value());
        break;
    case Kind::Tile:
        fill = m_onCard ? Theme::mix(l.hover, l.text, m_hover.value() * 0.1)
                        : Theme::mix(l.tile, l.hover, m_hover.value());
        break;
    case Kind::Solid:
        fill = Theme::mix(l.accent, l.text, m_hover.value() * 0.18);
        ink = l.ink;
        weight = 600;
        break;
    case Kind::Air:
        fill = Theme::mix(l.air, l.text, m_hover.value() * 0.15);
        ink = l.airInk;
        weight = 600;
        break;
    case Kind::Danger:
        fill = Theme::mix(Qt::white, QColor(0xFF, 0xDD, 0xDA), m_hover.value());
        ink = QColor(0x8E, 0x1F, 0x1B);
        weight = 600;
        break;
    }
    const QColor idle = fill;
    if (m_on.value() > 0) {
        fill = Theme::mix(idle, m_onFill ? m_onFill() : l.accent, m_on.value());
        ink = Theme::mix(ink, m_onInk ? m_onInk() : l.ink, m_on.value());
    }
    if (!isEnabled()) {
        fill = m_kind == Kind::Quiet ? QColor(Qt::transparent) : l.tile;
        ink = l.mute;
    }

    // A press is felt as the button giving way.
    const qreal in = m_press.value();
    const QRectF body = QRectF(rect()).adjusted(in, in, -in, -in);
    if (isEnabled() && m_kind == Kind::Solid) {
        Draw::round(painter, body, 7, Theme::accentFill(body, [&](const QColor &colour) {
            return Theme::mix(colour, l.text, m_hover.value() * 0.18);
        }));
    } else if (isEnabled() && m_on.value() > 0 && !m_onFill) {
        Draw::round(painter, body, 7, Theme::accentFill(body, [&](const QColor &colour) {
            return Theme::mix(idle, colour, m_on.value());
        }));
    } else {
        Draw::round(painter, body, 7, fill);
    }

    const QFont font = Theme::text(m_px, weight);
    const int textWidth = text().isEmpty() ? 0 : QFontMetrics(font).horizontalAdvance(text());
    const int iconSize = m_height >= 44 && text().isEmpty() ? 22 : 20;
    const int whole = (m_icon ? iconSize : 0) + (m_icon && textWidth ? 8 : 0) + textWidth;
    int x = (width() - whole) / 2;
    if (m_icon) {
        Icons::paint(painter, *m_icon, QRectF(x, (height() - iconSize) / 2, iconSize, iconSize), ink);
        x += iconSize + 8;
    }
    if (textWidth) {
        painter.setFont(font);
        painter.setPen(ink);
        painter.drawText(QRect(x, 0, textWidth + 2, height()), Qt::AlignLeft | Qt::AlignVCenter, text());
    }
    if (m_ring) {
        Draw::focus(painter, rect(), 7);
    }
}

// ---------------------------------------------------------------------------
// Switch
// ---------------------------------------------------------------------------

Switch::Switch(const QString &name, QWidget *parent)
    : QAbstractButton(parent)
{
    setCheckable(true);
    setAccessibleName(name);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    connect(this, &QAbstractButton::toggled, this, [this](bool on) { m_on.to(on ? 1 : 0); });
}

void Switch::focusInEvent(QFocusEvent *e) { m_ring = fromKeyboard(e); QAbstractButton::focusInEvent(e); }
void Switch::focusOutEvent(QFocusEvent *e) { m_ring = false; QAbstractButton::focusOutEvent(e); }

void Switch::paint(QPainter &painter, const QRectF &rect, qreal on, bool air)
{
    const Look &l = Theme::now();
    const auto over = [&](const QColor &colour) { return Theme::mix(l.groove, colour, on); };
    Draw::round(painter, rect, 6, air ? QBrush(over(l.air)) : Theme::accentFill(rect, over));
    const qreal side = rect.height() - 6;
    const qreal x = rect.left() + 3 + (rect.width() - 6 - side) * on;
    Draw::round(painter, QRectF(x, rect.top() + 3, side, side), 4,
                Theme::mix(l.text, air ? l.airInk : l.ink, on));
}

void Switch::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setOpacity(isEnabled() ? 1 : 0.5);
    paint(painter, rect(), m_on.value(), m_air);
    if (m_ring) {
        Draw::focus(painter, rect(), 6);
    }
}

// ---------------------------------------------------------------------------
// Segmented
// ---------------------------------------------------------------------------

Segmented::Segmented(const QStringList &options, QWidget *parent)
    : QWidget(parent)
    , m_options(options)
{
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    m_x.jump(cell(0).left());
    m_w.jump(cell(0).width());
}

int Segmented::wordsWidth() const
{
    const QFontMetrics metrics(Theme::text(15, 500));
    int width = 0;
    for (const QString &option : m_options) {
        width += metrics.horizontalAdvance(option);
    }
    return width;
}

QSize Segmented::sizeHint() const { return {wordsWidth() + int(m_options.size()) * 28 + 6, 38}; }
QSize Segmented::minimumSizeHint() const { return {wordsWidth() + int(m_options.size()) * 14 + 6, 38}; }

qreal Segmented::padding() const
{
    return std::clamp(qreal(width() - 6 - wordsWidth()) / qreal(m_options.size()), 10.0, 28.0);
}

void Segmented::resizeEvent(QResizeEvent *)
{
    m_x.jump(cell(m_current).left());
    m_w.jump(cell(m_current).width());
}

QRectF Segmented::cell(int index) const
{
    const QFontMetrics metrics(Theme::text(15, 500));
    const qreal room = padding();
    qreal x = 3;
    for (int i = 0; i < index; ++i) {
        x += metrics.horizontalAdvance(m_options.at(i)) + room;
    }
    return {x, 3, metrics.horizontalAdvance(m_options.at(index)) + room, 32};
}

int Segmented::cellAt(const QPointF &pos) const
{
    for (int i = 0; i < m_options.size(); ++i) {
        if (cell(i).contains(pos)) {
            return i;
        }
    }
    return -1;
}

void Segmented::setCurrent(int index)
{
    if (index < 0 || index >= m_options.size()) {
        return;
    }
    m_current = index;
    m_x.to(cell(index).left());
    m_w.to(cell(index).width());
    update();
}

void Segmented::choose(int index)
{
    if (index >= 0 && index < m_options.size() && index != m_current) {
        setCurrent(index);
        Q_EMIT chosen(index);
    }
}

void Segmented::mousePressEvent(QMouseEvent *event) { choose(cellAt(event->position())); }

void Segmented::mouseMoveEvent(QMouseEvent *event)
{
    const int hovered = cellAt(event->position());
    if (hovered != m_hovered) {
        m_hovered = hovered;
        update();
    }
}

void Segmented::leaveEvent(QEvent *) { m_hovered = -1; update(); }

void Segmented::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Left || event->key() == Qt::Key_Right) {
        choose(m_current + (event->key() == Qt::Key_Left ? -1 : 1));
        return;
    }
    QWidget::keyPressEvent(event);
}

void Segmented::focusInEvent(QFocusEvent *e) { m_ring = fromKeyboard(e); update(); }
void Segmented::focusOutEvent(QFocusEvent *) { m_ring = false; update(); }

void Segmented::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const Look &l = Theme::now();
    Draw::round(painter, rect(), 8, l.side);
    Draw::outline(painter, rect(), 8, l.line);
    const QRectF lit(m_x.value(), 3, m_w.value(), 32);
    Draw::round(painter, lit, 5, Theme::accentFill(lit));

    painter.setFont(Theme::text(15, 500));
    for (int i = 0; i < m_options.size(); ++i) {
        const QRectF where = cell(i);
        // The caption changes colour as the highlight passes under it, not
        // before and not after.
        const qreal cover = std::clamp(lit.intersected(where).width() / where.width(), 0.0, 1.0);
        painter.setPen(Theme::mix(i == m_hovered ? l.text : l.mute, l.ink, cover));
        painter.drawText(where, Qt::AlignCenter, m_options.at(i));
    }
    if (m_ring) {
        Draw::focus(painter, rect(), 8);
    }
}

// ---------------------------------------------------------------------------
// Slider
// ---------------------------------------------------------------------------

namespace {
constexpr int kHandle = 12;
/// How near the usual value the handle is caught by it, in pixels.
constexpr qreal kCatch = 4;
} // namespace

Slider::Slider(int minimum, int maximum, int usual, const QString &name, QWidget *parent)
    : QAbstractSlider(parent)
    , m_usual(usual)
{
    setOrientation(Qt::Horizontal);
    setRange(minimum, maximum);
    setSingleStep(5);
    setPageStep(20);
    setValue(usual);
    setAccessibleName(name);
    setToolTip(QCoreApplication::translate("sp::Slider", "%1. A double click returns it to %2 %.")
                   .arg(name).arg(usual));
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(this, &QAbstractSlider::valueChanged, this, [this] { update(); });
}

void Slider::setLevel(float level)
{
    if (m_level != level) {
        m_level = level;
        update();
    }
}

qreal Slider::xFor(int value) const
{
    const int span = std::max(1, maximum() - minimum());
    return kHandle / 2.0 + (width() - kHandle) * qreal(value - minimum()) / span;
}

int Slider::valueAt(qreal x) const
{
    if (std::abs(x - xFor(m_usual)) <= kCatch) {
        return m_usual;
    }
    const qreal part = std::clamp((x - kHandle / 2.0) / std::max(1, width() - kHandle), 0.0, 1.0);
    return minimum() + int(std::lround(part * (maximum() - minimum())));
}

void Slider::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        setSliderDown(true);
        setValue(valueAt(event->position().x()));
    }
}

void Slider::mouseMoveEvent(QMouseEvent *event)
{
    if (isSliderDown()) {
        setValue(valueAt(event->position().x()));
    }
}

void Slider::mouseReleaseEvent(QMouseEvent *) { setSliderDown(false); }
void Slider::mouseDoubleClickEvent(QMouseEvent *) { setValue(m_usual); }

void Slider::wheelEvent(QWheelEvent *event)
{
    // Inside a page that is scrolling right now the wheel belongs to the page:
    // the slider that happens to pass under the mouse would otherwise change
    // what the others hear, and nobody would notice.
    if (!(event->modifiers() & Qt::ControlModifier)) {
        for (QWidget *w = parentWidget(); w; w = w->parentWidget()) {
            const auto *area = qobject_cast<QAbstractScrollArea *>(w);
            if (area && area->verticalScrollBar()->maximum() > area->verticalScrollBar()->minimum()) {
                event->ignore();
                return;
            }
        }
    }
    setValue(value() + (event->angleDelta().y() > 0 ? singleStep() : -singleStep()));
    event->accept();
}

void Slider::enterEvent(QEnterEvent *event) { m_hover.to(1); QAbstractSlider::enterEvent(event); }
void Slider::leaveEvent(QEvent *event) { m_hover.to(0); QAbstractSlider::leaveEvent(event); }
void Slider::focusInEvent(QFocusEvent *e) { m_ring = fromKeyboard(e); update(); }
void Slider::focusOutEvent(QFocusEvent *) { m_ring = false; update(); }

void Slider::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::EnabledChange) {
        update();
    }
    QAbstractSlider::changeEvent(event);
}

void Slider::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setOpacity(isEnabled() ? 1 : 0.45);
    const Look &l = Theme::now();

    const bool metered = m_level >= 0;
    const qreal thick = metered ? 8 : 4;
    const QRectF track(0, (height() - thick) / 2, width(), thick);
    Draw::round(painter, track, thick / 2, l.groove);

    const qreal x = xFor(value());
    if (metered) {
        // The level cannot pass the handle: the handle is what limits it.
        QRectF level = track;
        level.setWidth(std::max(0.0, x * std::clamp(double(m_level), 0.0, 1.0)));
        Draw::round(painter, level, thick / 2, m_level > 0.95f ? Theme::danger() : l.air);
    } else {
        QRectF done = track;
        done.setWidth(x);
        // Of the whole track: under the handle it is always the colour of the place.
        Draw::round(painter, done, thick / 2, Theme::accentFill(track));
    }
    // The usual value: a notch, seen only where the handle is not.
    const qreal usual = xFor(m_usual);
    if (std::abs(usual - x) > kHandle) {
        Draw::round(painter, QRectF(usual - 1, track.center().y() - 5, 2, 10), 1,
                    usual < x && !metered ? l.ink : l.mute);
    }

    const qreal grow = m_hover.value() + (isSliderDown() ? 0.5 : 0);
    Draw::round(painter, QRectF(x - kHandle / 2.0, height() / 2.0 - 10 - grow, kHandle, 20 + grow * 2),
                3, l.text);
    if (m_ring) {
        Draw::focus(painter, rect(), 5);
    }
}

// ---------------------------------------------------------------------------
// Progress
// ---------------------------------------------------------------------------

Progress::Progress(const QString &name, QWidget *parent)
    : QWidget(parent)
{
    setAccessibleName(name);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
}

void Progress::setPercent(int percent)
{
    percent <= 0 ? m_done.jump(0) : m_done.to(std::min(percent, 100) / 100.0);
}

void Progress::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF track(0, height() / 2.0 - 3, width(), 6);
    Draw::round(painter, track, 3, Theme::now().groove);
    if (m_done.value() > 0) {
        QRectF done = track;
        done.setWidth(std::max(6.0, width() * m_done.value()));
        Draw::round(painter, done, 3, Theme::accentFill(track));
    }
}

// ---------------------------------------------------------------------------
// Choice
// ---------------------------------------------------------------------------

namespace {

/// One line of the list. Left to the style, the line under the mouse was filled
/// with the accent and its words stayed as they were: white on amber.
class ChoiceLine : public QStyledItemDelegate {
public:
    explicit ChoiceLine(QComboBox *box) : QStyledItemDelegate(box), m_box(box) {}

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const Look &l = Theme::now();
        painter->save();
        painter->setRenderHint(QPainter::Antialiasing);
        painter->fillRect(option.rect, l.popup);
        if (option.state & (QStyle::State_Selected | QStyle::State_MouseOver)) {
            Draw::round(*painter, QRectF(option.rect).adjusted(1, 1, -1, -1), 6, l.hover);
        }
        const bool current = index.row() == m_box->currentIndex();
        const QFont font = Theme::text(16, current ? 600 : 400);
        painter->setFont(font);
        painter->setPen(l.text);
        const QRect words = option.rect.adjusted(11, 0, -30, 0);
        painter->drawText(words, Qt::AlignLeft | Qt::AlignVCenter,
                          QFontMetrics(font).elidedText(index.data().toString(), Qt::ElideRight, words.width()));
        if (current) {
            Icons::paint(*painter, Icon::Check, QRectF(option.rect.right() - 25, option.rect.center().y() - 8, 18, 18), l.text);
        }
        painter->restore();
    }
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &index) const override
    {
        return {QFontMetrics(Theme::text(16, 600)).horizontalAdvance(index.data().toString()) + 50, 36};
    }

private:
    QComboBox *m_box;
};

} // namespace

Choice::Choice(const QString &name, QWidget *parent)
    : QComboBox(parent)
{
    setItemDelegate(new ChoiceLine(this));
    setAccessibleName(name);
    setCursor(Qt::PointingHandCursor);
    setMaxVisibleItems(14);
}

void Choice::showPopup()
{
    int width = 0;
    for (int i = 0; i < count(); ++i) {
        width = std::max(width, itemDelegate()->sizeHint({}, model()->index(i, 0)).width());
    }
    view()->setMinimumWidth(std::min(width + 24, 460));
    QComboBox::showPopup();
}

QSize Choice::sizeHint() const
{
    const QFontMetrics metrics(Theme::text(16));
    int width = 0;
    for (int i = 0; i < count(); ++i) {
        width = std::max(width, metrics.horizontalAdvance(itemText(i)));
    }
    return {std::min(width + 46, 280), 38};
}

void Choice::enterEvent(QEnterEvent *event) { m_hover.to(1); QComboBox::enterEvent(event); }
void Choice::leaveEvent(QEvent *event) { m_hover.to(0); QComboBox::leaveEvent(event); }

void Choice::wheelEvent(QWheelEvent *event)
{
    // A list that changes under a scrolling page is a setting changed by
    // accident and never noticed.
    event->ignore();
}

void Choice::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setOpacity(isEnabled() ? 1 : 0.55);
    const Look &l = Theme::now();
    Draw::round(painter, rect(), 7, Theme::mix(l.tile, l.hover, m_hover.value()));
    Draw::outline(painter, rect(), 7, hasFocus() ? l.mute : l.line);
    const QFont font = Theme::text(16);
    painter.setFont(font);
    painter.setPen(l.text);
    painter.drawText(rect().adjusted(12, 0, -30, 0), Qt::AlignLeft | Qt::AlignVCenter,
                     QFontMetrics(font).elidedText(currentText(), Qt::ElideRight, width() - 42));
    Icons::paint(painter, Icon::Down, QRectF(width() - 28, (height() - 18) / 2, 18, 18), l.mute);
}

// ---------------------------------------------------------------------------
// NavButton
// ---------------------------------------------------------------------------

NavButton::NavButton(Icon icon, const QString &name, QWidget *parent)
    : QAbstractButton(parent)
    , m_icon(icon)
{
    setText(name);
    setAccessibleName(name);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    setFixedHeight(34);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void NavButton::setBadge(const QString &text, bool on)
{
    m_badgeText = text;
    m_badge.to(on ? 1 : 0);
}

void NavButton::enterEvent(QEnterEvent *event) { m_hover.to(1); QAbstractButton::enterEvent(event); }
void NavButton::leaveEvent(QEvent *event) { m_hover.to(0); QAbstractButton::leaveEvent(event); }

void NavButton::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const Look &l = Theme::now();
    Draw::round(painter, rect(), 6, Theme::faded(l.tile, std::max(m_lit.value(), m_hover.value() * 0.5)));
    const QColor ink = Theme::mix(l.mute, l.text, std::max(m_lit.value(), m_hover.value()));
    Icons::paint(painter, m_icon, QRectF(10, (height() - 20) / 2, 20, 20),
                 Theme::mix(ink, l.accent, m_lit.value()));
    painter.setFont(Theme::text(16, 500));
    painter.setPen(ink);
    painter.drawText(QRect(41, 0, width() - 50, height()), Qt::AlignLeft | Qt::AlignVCenter, text());
    if (m_badge.value() > 0) {
        const QFont font = Theme::text(14, 600);
        const int wide = QFontMetrics(font).horizontalAdvance(m_badgeText) + 16;
        const QRectF pill(width() - wide - 9, (height() - 22) / 2, wide, 22);
        painter.setOpacity(m_badge.value());
        Draw::round(painter, pill, 4, l.air);
        painter.setFont(font);
        painter.setPen(l.airInk);
        painter.drawText(pill, Qt::AlignCenter, m_badgeText);
    }
    if (hasFocus()) {
        Draw::focus(painter, rect(), 6);
    }
}

// ---------------------------------------------------------------------------
// KeyButton
// ---------------------------------------------------------------------------

KeyButton::KeyButton(QWidget *parent)
    : QAbstractButton(parent)
{
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::TabFocus);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

QString KeyButton::caption() const
{
    return m_key.isEmpty() ? tr("none") : m_key;
}

void KeyButton::setKey(const QString &key)
{
    m_key = key;
    setAccessibleName(caption());
    updateGeometry();
    update();
}

QSize KeyButton::sizeHint() const
{
    return {std::max(44, QFontMetrics(Theme::title(16)).horizontalAdvance(caption()) + 24), 34};
}

void KeyButton::enterEvent(QEnterEvent *event) { m_hover.to(1); QAbstractButton::enterEvent(event); }
void KeyButton::leaveEvent(QEvent *event) { m_hover.to(0); QAbstractButton::leaveEvent(event); }

void KeyButton::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setOpacity(isEnabled() ? 1 : 0.5);
    const Look &l = Theme::now();
    const QColor ink = m_key.isEmpty() ? l.mute : l.text;
    const QRectF cap = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    Draw::round(painter, cap, 6, Theme::mix(l.ground, l.tile, m_hover.value()));
    QPen pen(l.mute, 1);
    if (m_key.isEmpty()) {
        pen.setStyle(Qt::DashLine);
    }
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    painter.drawRoundedRect(cap, 6, 6);
    if (!m_key.isEmpty()) {
        painter.setPen(QPen(l.mute, 2.4, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(QPointF(5, height() - 2.4), QPointF(width() - 5, height() - 2.4));
    }
    painter.setFont(Theme::title(16));
    painter.setPen(ink);
    painter.drawText(rect().adjusted(0, -1, 0, -1), Qt::AlignCenter, caption());
    if (hasFocus()) {
        Draw::focus(painter, rect(), 6);
    }
}

// ---------------------------------------------------------------------------
// Label
// ---------------------------------------------------------------------------

Label::Label(const QString &text, QWidget *parent)
    : QWidget(parent)
    , m_text(text)
    , m_font(Theme::text(16))
    , m_color([] { return Theme::now().text; })
{
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
}

void Label::setText(const QString &text)
{
    if (m_text != text) {
        m_text = text;
        updateGeometry();
        update();
    }
}

void Label::setFont(const QFont &font) { m_font = font; updateGeometry(); update(); }

QSize Label::sizeHint() const
{
    const QFontMetrics metrics(m_font);
    return {metrics.horizontalAdvance(m_text) + 2, metrics.height()};
}

void Label::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    const QFontMetrics metrics(m_font);
    const QString shown = metrics.elidedText(m_text, Qt::ElideRight, width());
    setToolTip(shown == m_text ? QString() : m_text);
    painter.setFont(m_font);
    painter.setPen(m_color());
    painter.drawText(rect(), int(m_alignment) | Qt::TextSingleLine, shown);
}

// ---------------------------------------------------------------------------
// Toast
// ---------------------------------------------------------------------------

Toast::Toast(QWidget *parent)
    : QWidget(parent)
    , m_button(new Button(QString(), this, Button::Kind::Tile))
    , m_timer(new QTimer(this))
{
    m_button->setOnCard();
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, &Toast::dismiss);
    connect(m_button, &QAbstractButton::clicked, this, [this] {
        const auto act = m_act;
        dismiss();
        if (act) {
            act();
        }
    });
    m_button->hide();
    parent->installEventFilter(this);
    hide();
}

void Toast::say(const QString &text) { open(text, {}, {}); }

void Toast::say(const QString &text, const QString &action, const std::function<void()> &act)
{
    open(text, action, act);
}

void Toast::open(const QString &text, const QString &action, const std::function<void()> &act)
{
    m_text = text;
    setAccessibleName(text); // it is drawn, and a screen reader does not see that
    m_act = act;
    m_button->setText(action);
    m_button->setVisible(!action.isEmpty());

    const bool wasShown = isVisible();
    show();
    raise();
    if (!wasShown) {
        m_show.jump(0);
    }
    m_show.to(1);
    place();

    // Long enough to read it and to decide whether to undo.
    m_timer->start(int(std::max<qsizetype>(4500, 2500 + text.size() * 60)));
}

void Toast::dismiss()
{
    m_timer->stop();
    m_act = {};
    m_show.to(0);
    QTimer::singleShot(int(190 * Motion::speed()), this, [this] {
        if (m_show.target() == 0) {
            hide();
        }
    });
}

void Toast::setLift(int px) { m_lift = px; place(); }

void Toast::place()
{
    const int room = parentWidget()->width() - 32;
    const QFontMetrics metrics(Theme::text(16));
    const int action = m_button->isVisibleTo(this) ? m_button->sizeHint().width() + 4 : 12;
    int textWidth = metrics.horizontalAdvance(m_text) + 4;
    int lines = 1;
    if (textWidth + action + 22 > room) {
        textWidth = room - action - 22;
        lines = metrics.boundingRect(QRect(0, 0, textWidth, 1000), Qt::TextWordWrap, m_text).height()
              / metrics.lineSpacing();
    }
    resize(textWidth + action + 22, std::max(48, lines * metrics.lineSpacing() + 22));
    move((parentWidget()->width() - width()) / 2, parentWidget()->height() - m_lift - height());
    m_button->resize(m_button->sizeHint());
    m_button->move(width() - m_button->width() - 5, (height() - m_button->height()) / 2);
}

bool Toast::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Resize && isVisible()) {
        place();
    }
    return QWidget::eventFilter(watched, event);
}

void Toast::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const Look &l = Theme::now();
    // It rises into place: the eye is caught by the movement, not by a jump.
    painter.setOpacity(m_show.value());
    painter.translate(0, (1 - m_show.value()) * 10);
    Draw::round(painter, rect(), 9, l.popup);
    Draw::outline(painter, rect(), 9, l.mute);
    painter.setFont(Theme::text(16));
    painter.setPen(l.text);
    const int right = m_button->isVisibleTo(this) ? m_button->width() + 8 : 14;
    painter.drawText(rect().adjusted(18, 0, -right, 0),
                     int(Qt::AlignVCenter | Qt::AlignLeft) | Qt::TextWordWrap, m_text);
}

} // namespace sp
