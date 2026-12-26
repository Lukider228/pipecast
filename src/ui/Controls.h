#pragma once

#include "ui/Icons.h"
#include "ui/Motion.h"

#include <QAbstractButton>
#include <QAbstractSlider>
#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QStringList>

#include <functional>
#include <optional>

namespace sp {

/// Shared drawing. A tile, a button and a menu row are the same rounded
/// rectangle, and they have to stay the same one.
namespace Draw {
void round(QPainter &painter, const QRectF &rect, qreal radius, const QColor &fill);
void round(QPainter &painter, const QRectF &rect, qreal radius, const QBrush &fill);
void outline(QPainter &painter, const QRectF &rect, qreal radius, const QColor &color,
             qreal width = 1);
/// The ring around whatever the keyboard is on.
void focus(QPainter &painter, const QRectF &rect, qreal radius);
/// Text in at most `lines` lines, the last one elided. Returns the height
/// taken.
int text(QPainter &painter, const QRect &rect, const QString &text, const QFont &font,
         const QColor &color, int lines);
/// A key as it looks on a keyboard. Returns the width taken; `right` is its
/// right edge.
int keyCap(QPainter &painter, int right, int top, const QString &key, const QColor &color);
int keyCapWidth(const QString &key);
/// A key one could press with a finger. `down`: how far it has gone, 0…1. A lit one
/// has just been pressed.
void bigKey(QPainter &painter, const QRectF &key, const QString &caption, qreal down, qreal lit,
            const QColor &edge, const QColor &ink);
/// As wide as its name needs, and no wider than `room`.
int bigKeyWidth(const QString &caption, int room);
/// The way from one thing to the next. While it is closed there is a cross on it;
/// as it opens, 0…1, an arrow grows out of the place where that was.
void way(QPainter &painter, qreal from, qreal to, qreal y, qreal open);
/// "Num 3" → "3": on a tile the digit is what the eye is looking for.
QString shortKey(const QString &key);
} // namespace Draw

/// A button. What it looks like says how much it weighs.
class Button : public QAbstractButton {
    Q_OBJECT
public:
    enum class Kind {
        Quiet,  ///< no ground until the mouse is over it
        Tile,   ///< an ordinary button
        Solid,  ///< the one thing to do here
        Air,    ///< going on the air
        Danger, ///< on the red banner
    };

    explicit Button(const QString &text, QWidget *parent = nullptr, Kind kind = Kind::Tile);
    Button(Icon icon, const QString &tip, QWidget *parent = nullptr, Kind kind = Kind::Quiet);

    void setKind(Kind kind);
    /// It stands on a card and not in the window. A card may be of the very colour
    /// of a tile, and a button on it looked like words with nothing around them.
    void setOnCard();
    void setIcon(Icon icon);
    void setHeight(int px);
    void setPixelSize(int px);
    /// What it is filled with while it is switched on, if not with the accent.
    void setCheckedColors(const std::function<QColor()> &fill, const std::function<QColor()> &ink);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void init();

    Kind                m_kind;
    bool                m_onCard = false;
    std::optional<Icon> m_icon;
    int                 m_height = 40;
    int                 m_px = 16;
    Motion              m_hover{this};
    Motion              m_press{this, 80};
    Motion              m_on{this, 160};
    bool                m_ring = false;
    std::function<QColor()> m_onFill;
    std::function<QColor()> m_onInk;
};

/// On or off.
class Switch : public QAbstractButton {
    Q_OBJECT
public:
    explicit Switch(const QString &name, QWidget *parent = nullptr);
    /// Green for what goes on the air, plain for everything else.
    void setAir(bool on) { m_air = on; update(); }
    QSize sizeHint() const override { return {46, 26}; }
    QSize minimumSizeHint() const override { return sizeHint(); }

    static void paint(QPainter &painter, const QRectF &rect, qreal on, bool air);

protected:
    void paintEvent(QPaintEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private:
    Motion m_on{this, 160};
    bool   m_air = false;
    bool   m_ring = false;
};

/// One of a few, all of them in view. For a choice between two ways of
/// working, where a switch would leave one of them without a name.
class Segmented : public QWidget {
    Q_OBJECT
public:
    explicit Segmented(const QStringList &options, QWidget *parent = nullptr);
    int  current() const { return m_current; }
    void setCurrent(int index);
    QSize sizeHint() const override;
    /// The words closer together, for a narrow window.
    QSize minimumSizeHint() const override;

Q_SIGNALS:
    void chosen(int index);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private:
    int    wordsWidth() const;
    qreal  padding() const;
    QRectF cell(int index) const;
    int    cellAt(const QPointF &pos) const;
    void   choose(int index);
    void   resizeEvent(QResizeEvent *event) override;

    QStringList m_options;
    int         m_current = 0;
    int         m_hovered = -1;
    bool        m_ring = false;
    Motion      m_x{this, 180};
    Motion      m_w{this, 180};
};

/// How far something has got. There is nothing to press or to move in it.
class Progress : public QWidget {
    Q_OBJECT
public:
    explicit Progress(const QString &name, QWidget *parent = nullptr);
    /// In hundredths. Nought begins anew, without going back all the way first.
    void setPercent(int percent);
    QSize sizeHint() const override { return {170, 38}; }
    QSize minimumSizeHint() const override { return {40, 38}; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    Motion m_done{this, 400};
};

/// A slider that goes where it is pressed.
///
/// The usual value is marked on the track and catches the handle nearby;
/// a double click returns to it. There used to be a separate "return" button
/// next to every slider for that.
class Slider : public QAbstractSlider {
    Q_OBJECT
public:
    Slider(int minimum, int maximum, int usual, const QString &name, QWidget *parent = nullptr);

    /// Show how loud it is right now inside the track, 0…1. Negative: do not.
    void setLevel(float level);
    QSize sizeHint() const override { return {140, 26}; }
    QSize minimumSizeHint() const override { return {60, 26}; }

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void changeEvent(QEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;

private:
    qreal xFor(int value) const;
    int   valueAt(qreal x) const;

    int    m_usual;
    float  m_level = -1;
    bool   m_ring = false;
    Motion m_hover{this};
};

/// A place to go to, in a column of them: an icon, a name, and a badge if
/// something is going on there.
class NavButton : public QAbstractButton {
    Q_OBJECT
public:
    NavButton(Icon icon, const QString &name, QWidget *parent);
    void setLit(bool on) { m_lit.to(on ? 1 : 0); }
    void setBadge(const QString &text, bool on);

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    Icon    m_icon;
    QString m_badgeText;
    Motion  m_lit{this, 160};
    Motion  m_badge{this, 200};
    Motion  m_hover{this};
};

/// A drop-down list in the program's own look, the list itself included.
class Choice : public QComboBox {
    Q_OBJECT
public:
    explicit Choice(const QString &name, QWidget *parent = nullptr);
    /// The list is as wide as its longest line, whatever the box is.
    void showPopup() override;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return {90, 38}; }

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    Motion m_hover{this};
};

/// A key that something is bound to; pressing it asks for another one.
class KeyButton : public QAbstractButton {
    Q_OBJECT
public:
    explicit KeyButton(QWidget *parent = nullptr);
    /// The key's name, or nothing if there is none.
    void setKey(const QString &key);
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    QString caption() const;

    QString m_key;
    Motion  m_hover{this};
};

/// A label that gives way: it takes what room there is and elides the rest,
/// instead of demanding its full length from the window. One long hint once
/// stretched the whole catalog by itself.
class Label : public QWidget {
    Q_OBJECT
public:
    explicit Label(const QString &text = {}, QWidget *parent = nullptr);
    void setText(const QString &text);
    QString text() const { return m_text; }
    void setFont(const QFont &font);
    /// Taken anew at every repaint, so that it follows the theme.
    void setColor(const std::function<QColor()> &color) { m_color = color; update(); }
    void setAlignment(Qt::Alignment alignment) { m_alignment = alignment; update(); }
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return {0, sizeHint().height()}; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString   m_text;
    QFont     m_font;
    Qt::Alignment m_alignment = Qt::AlignLeft | Qt::AlignVCenter;
    std::function<QColor()> m_color;
};

/// A message at the bottom of the window, with a way back if there is one.
///
/// Instead of the status bar and of boxes that have to be dismissed. "Moved",
/// "deleted" and "the key now plays something else" are not questions; they
/// are news, and the only useful thing to do about them is to undo.
class Toast : public QWidget {
    Q_OBJECT
public:
    explicit Toast(QWidget *parent);

    void say(const QString &text);
    void say(const QString &text, const QString &action, const std::function<void()> &act);
    void dismiss();
    QString message() const { return isVisible() ? m_text : QString(); }

    /// Stand centred, this far above the parent's bottom edge.
    void setLift(int px);

protected:
    void paintEvent(QPaintEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void open(const QString &text, const QString &action, const std::function<void()> &act);
    void place();

    QString  m_text;
    Button  *m_button = nullptr;
    std::function<void()> m_act;
    QTimer  *m_timer = nullptr;
    int      m_lift = 160;
    Motion   m_show{this, 180};
};

} // namespace sp
