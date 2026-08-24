#pragma once

#include <QColor>
#include <QPalette>
#include <QList>
#include <QString>

namespace sp {

/// The application's colour schemes.
///
/// Not "pick any of sixteen million", but a handful of ready-made options.
/// A curated set always looks better than a home-made one: the accent
/// takes part in hovering, pressing, selection and in the glow of the tile
/// that is playing, and every one of those shades is derived from the main
/// colour. Handing that to RGB sliders means guaranteed combinations in
/// which the text cannot be read.
///
/// The background and the text come from the KDE theme and the scheme does
/// not touch them: the application should stay in keeping with both dark
/// and light surroundings. Only what shows state is painted in our own
/// colour.
namespace Theme {

struct Scheme {
    const char *id;
    const char *name; ///< what it is called for a human
    const char *hex;  ///< the main accent
};

/// The order matters: the default comes first — the same violet as in the
/// icon.
const QList<Scheme> &schemes();

/// Select a scheme by id. An unknown id falls back to the default rather
/// than bringing the application down: the config may have arrived from a
/// future version or been edited by hand.
void setScheme(const QString &id);
QString currentScheme();

/// The current accent. This is what everything drawn by hand is painted
/// with.
QColor accent();

/// Shades derived from the accent — so they do not scatter through the
/// code as separate constants and always change along with it.
QColor accentHover();
QColor accentPressed();

/// The global style sheet for the current scheme.
QString applicationStyleSheet();

/// Repaint the selection colour in the scheme's colour.
///
/// The style sheet does not reach everything: lists, trees and side panels
/// take their selection from the palette, not from CSS. Because of that
/// the settings glowed system blue while the rest of the application was
/// violet — it looked like two different applications in one window.
QPalette tunedPalette(const QPalette &base);

} // namespace Theme

/// A short hand for drawing code.
inline QColor kAccentColor() { return Theme::accent(); }

} // namespace sp
