#include "ui/ColourPicker.h"

#include "ui/Controls.h"
#include "ui/Theme.h"

#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWidgetAction>

#include <algorithm>

namespace sp {

// ---------------------------------------------------------------------------
// Flow
// ---------------------------------------------------------------------------

Flow::Flow(int gap, QWidget *parent)
    : QWidget(parent)
    , m_gap(gap)
{
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void Flow::add(QWidget *cell)
{
    cell->setParent(this);
    cell->show();
    m_cells.append(cell);
    setMinimumHeight(cell->sizeHint().height());
}

void Flow::breakLine() { m_breaks.append(m_cells.size()); }

void Flow::resizeEvent(QResizeEvent *)
{
    int longest = 0;
    for (qsizetype i = 0, line = 0; i < m_cells.size(); ++i) {
        line = (m_breaks.contains(i) ? 0 : line) + m_cells.at(i)->sizeHint().width() + m_gap;
        longest = std::max(longest, int(line));
    }
    const bool whole = longest - m_gap <= width();
    int x = 0;
    int y = 0;
    int line = 0;
    for (qsizetype i = 0; i < m_cells.size(); ++i) {
        const QSize size = m_cells.at(i)->sizeHint();
        if (x > 0 && (x + size.width() > width() || (whole && m_breaks.contains(i)))) {
            x = 0;
            y += line + m_gap;
        }
        m_cells.at(i)->setGeometry(QRect(QPoint(x, y), size));
        x += size.width() + m_gap;
        line = size.height();
    }
    setFixedHeight(std::max(1, y + line));
}

// ---------------------------------------------------------------------------
// ColourPicker
// ---------------------------------------------------------------------------

ColourPicker::ColourPicker(const QColor &start, QWidget *parent)
    : QWidget(parent)
    , m_hue(std::max(0.0f, start.hsvHueF()))
    , m_saturation(start.hsvSaturationF())
    , m_value(start.valueF())
{
    setFixedSize(256, 246);
    setCursor(Qt::CrossCursor);
    m_number = new QLineEdit(colour().name(), this);
    m_number->setGeometry(8, 202, width() - 16, 38);
    m_number->setAccessibleName(tr("The colour as a number"));
    m_number->setCursor(Qt::IBeamCursor);
    connect(m_number, &QLineEdit::textEdited, this, [this](const QString &text) {
        const QString whole = text.startsWith(QLatin1Char('#')) ? text : QLatin1Char('#') + text;
        const QColor typed = whole.size() == 7 ? QColor::fromString(whole) : QColor();
        if (typed.isValid()) {
            m_hue = std::max(0.0f, typed.hsvHueF());
            m_saturation = typed.hsvSaturationF();
            m_value = typed.valueF();
            update();
            Q_EMIT changed(colour(), true);
        }
    });
}

QColor ColourPicker::colour() const
{
    return QColor::fromHsvF(float(std::min(m_hue, 0.9999)), float(m_saturation), float(m_value));
}

QRectF ColourPicker::square() const { return {8, 8, width() - 16.0, 154}; }
QRectF ColourPicker::strip() const { return {8, 174, width() - 16.0, 16}; }

void ColourPicker::follow(const QPointF &at)
{
    const QRectF box = m_held == Held::Square ? square() : strip();
    const qreal x = std::clamp((at.x() - box.left()) / box.width(), 0.0, 1.0);
    if (m_held == Held::Square) {
        m_saturation = x;
        m_value = 1 - std::clamp((at.y() - box.top()) / box.height(), 0.0, 1.0);
    } else {
        m_hue = x;
    }
    m_number->setText(colour().name());
    update();
    Q_EMIT changed(colour(), false);
}

void ColourPicker::mousePressEvent(QMouseEvent *event)
{
    m_held = square().contains(event->position()) ? Held::Square
           : strip().adjusted(0, -5, 0, 5).contains(event->position()) ? Held::Strip : Held::Nothing;
    if (m_held != Held::Nothing) {
        follow(event->position());
    }
}

void ColourPicker::mouseMoveEvent(QMouseEvent *event)
{
    if (m_held != Held::Nothing) {
        follow(event->position());
    }
}

void ColourPicker::mouseReleaseEvent(QMouseEvent *)
{
    if (m_held != Held::Nothing) {
        m_held = Held::Nothing;
        Q_EMIT changed(colour(), true);
    }
}

void ColourPicker::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const QRectF box = square();
    QPainterPath shape;
    shape.addRoundedRect(box, 7, 7);
    painter.fillPath(shape, QColor::fromHsvF(float(std::min(m_hue, 0.9999)), 1, 1));
    QLinearGradient white(box.topLeft(), box.topRight());
    white.setColorAt(0, Qt::white);
    white.setColorAt(1, QColor(255, 255, 255, 0));
    painter.fillPath(shape, white);
    QLinearGradient black(box.topLeft(), box.bottomLeft());
    black.setColorAt(0, QColor(0, 0, 0, 0));
    black.setColorAt(1, Qt::black);
    painter.fillPath(shape, black);

    const QRectF bar = strip();
    QLinearGradient hues(bar.topLeft(), bar.topRight());
    for (int i = 0; i <= 6; ++i) {
        hues.setColorAt(i / 6.0, QColor::fromHsvF(float(i % 6) / 6, 1, 1));
    }
    QPainterPath line;
    line.addRoundedRect(bar, 8, 8);
    painter.fillPath(line, hues);

    const auto handle = [&painter](const QPointF &at, qreal radius, const QColor &fill) {
        painter.setPen(QPen(QColor(0, 0, 0, 120), 1));
        painter.setBrush(Qt::white);
        painter.drawEllipse(at, radius, radius);
        painter.setPen(Qt::NoPen);
        painter.setBrush(fill);
        painter.drawEllipse(at, radius - 3, radius - 3);
    };
    handle({box.left() + m_saturation * box.width(), box.top() + (1 - m_value) * box.height()}, 9, colour());
    handle({bar.left() + m_hue * bar.width(), bar.center().y()}, 11,
           QColor::fromHsvF(float(std::min(m_hue, 0.9999)), 1, 1));
}

// ---------------------------------------------------------------------------
// ColourRow
// ---------------------------------------------------------------------------

/// One of them. The ring around the chosen one stands off a little: on a
/// colour close to the ground it would not be seen otherwise.
class ColourRow::Dot : public QAbstractButton {
public:
    enum class What { Usual, Offered, Own };
    Dot(What what, const QColor &colour, ColourRow *row)
        : QAbstractButton(row), what(what), colour(colour), m_row(row)
    {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        connect(this, &QAbstractButton::toggled, this, [this](bool on) { m_on.jump(on ? 1 : 0); });
    }
    QSize sizeHint() const override { return {38, 38}; }
    const What what;
    const QColor colour;

protected:
    void enterEvent(QEnterEvent *event) override { m_hover.to(1); QAbstractButton::enterEvent(event); }
    void leaveEvent(QEvent *event) override { m_hover.to(0); QAbstractButton::leaveEvent(event); }
    void nextCheckState() override {} // it is the row that decides
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Look &l = Theme::now();
        const QPointF centre(width() / 2.0, height() / 2.0);
        if (m_on.value() > 0) {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(Theme::faded(l.text, m_on.value()), 2));
            painter.drawEllipse(centre, 17.5, 17.5);
        }
        const qreal radius = 14 - m_on.value() + m_hover.value() * (1 - m_on.value());
        painter.setPen(Qt::NoPen);
        QColor ground = what == What::Usual ? m_row->m_usual().accent : colour;
        if (what == What::Usual) {
            painter.setBrush(Theme::accentFill(m_row->m_usual(), rect().adjusted(5, 5, -5, -5)));
        } else if (what == What::Own) {
            if (isChecked()) {
                ground = m_row->m_chosen;
                painter.setBrush(ground);
            } else {
                QConicalGradient all(centre, 90);
                for (int i = 0; i <= 6; ++i) {
                    all.setColorAt(i / 6.0, QColor::fromHsvF(float(i % 6) / 6, 0.75f, 1));
                }
                painter.setBrush(all);
                ground = Qt::white;
            }
        } else {
            painter.setBrush(ground);
        }
        painter.drawEllipse(centre, radius, radius);
        const Icon icon = what == What::Usual ? Icon::Link : what == What::Own ? Icon::Pen : Icon::Check;
        if (what != What::Offered || m_on.value() > 0) {
            QColor ink = Theme::inkOn(ground);
            ink.setAlphaF(float(what == What::Offered ? m_on.value() : 1.0));
            Icons::paint(painter, icon, QRectF(centre.x() - 9, centre.y() - 9, 18, 18), ink);
        }
        if (hasFocus() && !isChecked()) {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(l.mute, 1.5));
            painter.drawEllipse(centre, 17.5, 17.5);
        }
    }

private:
    ColourRow *m_row;
    Motion m_on{this, 140};
    Motion m_hover{this};
};

const QList<QColor> &ColourRow::offered()
{
    static const QList<QColor> colours = [] {
        QList<QColor> list;
        for (const char *code : {"#FFC845", "#FF9147", "#FF6464", "#FF72B0", "#C98BFF", "#8F9BFF",
                                 "#58B4FF", "#3FDDE0", "#4FD88B", "#B4E04C", "#E8E9EE"}) {
            list.append(QColor::fromString(QLatin1String(code)));
        }
        return list;
    }();
    return colours;
}

ColourRow::ColourRow(const QString &name, const QString &usualName, const std::function<const Look &()> &usual,
                     QWidget *parent)
    : Flow(4, parent)
    , m_usual(usual)
{
    setAccessibleName(name);
    const auto dot = [this](Dot::What what, const QColor &colour, const QString &tip) {
        auto *button = new Dot(what, colour, this);
        button->setToolTip(tip);
        button->setAccessibleName(tip);
        connect(button, &QAbstractButton::clicked, this, [this, button] {
            if (button->what == Dot::What::Own) {
                openPicker();
                return;
            }
            if (!button->isChecked()) {
                setChosen(button->colour);
                Q_EMIT chosen(m_chosen, true);
            }
        });
        m_dots.append(button);
        add(button);
    };
    dot(Dot::What::Usual, {}, usualName);
    for (const QColor &colour : offered()) {
        dot(Dot::What::Offered, colour, colour.name());
    }
    dot(Dot::What::Own, {}, tr("Any other colour…"));
    setChosen({});
}

void ColourRow::setChosen(const QColor &colour)
{
    m_chosen = colour;
    for (Dot *dot : std::as_const(m_dots)) {
        const bool own = colour.isValid() && !offered().contains(colour);
        dot->setChecked(dot->what == Dot::What::Usual   ? !colour.isValid()
                        : dot->what == Dot::What::Own ? own : dot->colour == colour);
        dot->update();
    }
}

void ColourRow::openPicker()
{
    QMenu menu(this);
    menu.setAttribute(Qt::WA_TranslucentBackground);
    auto *picker = new ColourPicker(m_chosen.isValid() ? m_chosen : m_usual().accent, &menu);
    connect(picker, &ColourPicker::changed, this, [this](const QColor &colour, bool finished) {
        setChosen(colour);
        Q_EMIT chosen(colour, finished);
    });
    auto *action = new QWidgetAction(&menu);
    action->setDefaultWidget(picker);
    menu.addAction(action);
    menu.exec(m_dots.last()->mapToGlobal(QPoint(-110, m_dots.last()->height() + 6)));
}

} // namespace sp
