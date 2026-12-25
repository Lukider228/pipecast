#pragma once

#include <QColor>
#include <QFont>
#include <QList>
#include <QObject>
#include <QString>

#include <array>

class QApplication;
class QPainter;
class QRectF;

namespace sp {

/// One complete look of the program: the ground, everything that stands on
/// it, and the one colour that means "this is playing".
///
/// The colours are the program's own rather than the desktop's. Every ground
/// comes with an accent made for it; another one can be put in its place, and
/// is then brought to where it can be seen and written on.
struct Look {
    const char *id;
    const char *name; ///< for the translator, context "Theme"
    bool        dark;

    QColor ground; ///< behind the tiles
    QColor side;   ///< the sidebar and the bar at the bottom
    QColor tile;
    QColor hover;
    QColor line;
    QColor text;
    QColor mute;   ///< text of lesser importance; still readable on a tile
    QColor well;   ///< behind the timeline
    QColor axis;
    QColor groove; ///< the empty part of a slider, a switch that is off
    QColor popup;

    QColor accent; ///< playing, and everybody hears it
    QColor ink;    ///< what is written on the accent
    /// Playing for you alone. Deliberately without a colour: what has one
    /// goes out to others, what has none does not.
    QColor own;
    QColor ownInk; ///< what is written on that
    QColor air;    ///< programs on the air
    QColor airInk;

    /// The categories, told apart by the colour of their waves.
    std::array<QColor, 8> hues;
};

namespace Theme {

const QList<Look> &looks();
/// What everything is drawn with: the chosen look, with the chosen accent, or
/// the nuclear one.
const Look &now();
/// An unknown id silently means the usual look.
void set(const QString &id);
QString currentId();
QString usualId();

/// An accent of one's own instead of the look's. An invalid colour gives the
/// look's back.
void setAccent(const QColor &color);
QColor chosenAccent();
/// The accent the chosen theme comes with, whatever is in its place now.
QColor themeAccent();
/// The accent of the usual theme: the colour the program is shipped in.
QColor usualAccent();
/// The colour of the program's mark, apart from everything else. An invalid
/// one means "like the accent".
void setIconColour(const QColor &color);
QColor chosenIconColour();
QColor iconColour();

/// While the overdrive is on, the whole window says so: whatever theme there
/// was, it is red and black with the yellow of a warning sign.
void setNuclear(bool on);
bool nuclear();

/// Black or white, whichever can be read on this.
QColor inkOn(const QColor &ground);
/// How far apart two colours are to the eye, 1…21; 4.5 is needed for text.
double contrast(const QColor &a, const QColor &b);
/// The same hue, lighter or darker, until it stands out against `ground`.
QColor visibleOn(const QColor &color, const QColor &ground, double least);

/// Danger is the same in every look: it must not depend on taste.
inline QColor danger() { return QColor(0xC9, 0x36, 0x30); }
QColor dangerText();

QColor hue(int index);

/// Plain text, and the condensed face for names and headings. Sizes are in
/// pixels: everything around them is laid out in pixels too, and a font that
/// follows the desktop's setting would walk out of its place.
QFont text(int px, int weight = QFont::Normal);
QFont title(int px, int weight = QFont::DemiBold);

/// Whether the design's own typeface is installed.
bool hasOwnFont();

/// Style the application: the palette, the sheet for the ready-made controls,
/// and the colour of the window's title bar.
void apply(QApplication &app);
/// Only repaint. For a colour that is still being dragged: the sheet is worked
/// into every widget anew, and that is too much for every step of the mouse.
void repaint();

QColor mix(const QColor &from, const QColor &to, qreal amount);
QColor faded(const QColor &color, qreal alpha);

/// Emits changed() after set(). A widget that keeps something drawn listens;
/// everything else is simply repainted.
class Notifier : public QObject {
    Q_OBJECT
Q_SIGNALS:
    void changed();
};
Notifier *notifier();

} // namespace Theme
} // namespace sp
