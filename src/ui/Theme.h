#pragma once

#include <QBrush>
#include <QColor>
#include <QFont>
#include <QList>
#include <QObject>
#include <QString>

#include <array>
#include <functional>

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

    /// What a category is marked with: a square beside its name, and nothing
    /// larger. Chosen by hand, they know nothing of the look they come into.
    std::array<QColor, 8> hues;

    /// What is filled with the accent may pass from one colour into another, from
    /// left to right, as gold does in the light. Most looks have neither of the
    /// two and are filled plainly.
    QColor from{};
    QColor to{};
    bool   shines() const { return from.isValid(); }

    /// The wave of a sound that is silent, wherever there is one: a quiet relative
    /// of the accent. If the look does not name it, it is worked out.
    QColor wave{};
};

namespace Theme {

const QList<Look> &looks();
/// What everything is drawn with: the chosen look, with the chosen accent, or
/// the nuclear one.
const Look &now();
/// The chosen look as it comes, whatever accent is in the place of its own.
const Look &chosen();
/// An unknown id silently means the usual look.
void set(const QString &id);
QString currentId();
QString usualId();

/// An accent of one's own instead of the look's. An invalid colour gives the
/// look's back.
void setAccent(const QColor &color);
QColor chosenAccent();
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

/// What is done to every colour of a fill: mixed into another one, or faded.
using Turn = std::function<QColor(const QColor &)>;
/// The accent as what to fill this place with. Everything that is filled with it
/// asks here; a line or a word is drawn in `accent` itself.
QBrush accentFill(const QRectF &where, const Turn &turn = {});
QBrush accentFill(const Look &look, const QRectF &where, const Turn &turn = {});
/// The ground of the program's mark.
QBrush iconFill(const QRectF &where);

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
/// The same in two halves. The inside is the window itself, and it is quick:
/// good for every step of a colour that is being dragged about. The outside is
/// what other programs draw, the title bar, the icon in the task bar and in the
/// tray. They have to be told, and not more often than they can follow.
void applyInside(QApplication &app);
void applyOutside(QApplication &app);

QColor mix(const QColor &from, const QColor &to, qreal amount);
QColor faded(const QColor &color, qreal alpha);

class Notifier : public QObject {
    Q_OBJECT
Q_SIGNALS:
    /// The inside. A widget that keeps something drawn listens; everything else
    /// is simply repainted.
    void changed();
    /// The outside.
    void changedOutside();
};
Notifier *notifier();

} // namespace Theme
} // namespace sp
