#include "ui/Theme.h"

#include <QCoreApplication>

namespace sp {
namespace Theme {
namespace {

/// The schemes are chosen so that each one reads on both a dark and a
/// light background. Accents that are too dark or too pale did not make
/// it in: the first kind merges with a dark theme, the second with a
/// light one.
const QList<Scheme> kSchemes = {
    {"violet", QT_TRANSLATE_NOOP("Theme", "Violet"), "#6C5CE7"},
    {"ocean",  QT_TRANSLATE_NOOP("Theme", "Ocean"),  "#1E9AF0"},
    {"mint",   QT_TRANSLATE_NOOP("Theme", "Mint"),   "#12B886"},
    {"amber",  QT_TRANSLATE_NOOP("Theme", "Amber"),  "#E8A317"},
    {"coral",  QT_TRANSLATE_NOOP("Theme", "Coral"),  "#F0555F"},
    {"orchid", QT_TRANSLATE_NOOP("Theme", "Orchid"), "#D45BC8"},
    {"steel",  QT_TRANSLATE_NOOP("Theme", "Steel"),  "#7A8AA0"},
};

QString g_current = QStringLiteral("violet");

const Scheme &currentSchemeRef()
{
    for (const Scheme &s : kSchemes) {
        if (g_current == QLatin1String(s.id)) {
            return s;
        }
    }
    return kSchemes.first();
}

/// A string like "108, 92, 231" — for rgba() in the style sheet.
QString rgbList(const QColor &c)
{
    return QStringLiteral("%1, %2, %3").arg(c.red()).arg(c.green()).arg(c.blue());
}

} // namespace

const QList<Scheme> &schemes()
{
    return kSchemes;
}

void setScheme(const QString &id)
{
    for (const Scheme &s : kSchemes) {
        if (id == QLatin1String(s.id)) {
            g_current = id;
            return;
        }
    }
    g_current = QLatin1String(kSchemes.first().id);
}

QString currentScheme()
{
    return g_current;
}

QColor accent()
{
    return QColor(QLatin1String(currentSchemeRef().hex));
}

QColor accentHover()
{
    // Lighter than the main colour, but not washed out: the highlight
    // has to read as the same colour, not a different one.
    return accent().lighter(118);
}

QColor accentPressed()
{
    return accent().darker(112);
}

QPalette tunedPalette(const QPalette &base)
{
    QPalette palette = base;

    // Selection only. The background and the text stay with the desktop
    // theme: the application should be in keeping with dark and light
    // surroundings alike.
    palette.setColor(QPalette::Highlight, accent());
    palette.setColor(QPalette::HighlightedText, Qt::white);
    // An inactive window gets the same colour, but muted: otherwise the
    // selection disappears entirely the moment you switch to another
    // window.
    QColor dimmed = accent();
    dimmed.setAlphaF(0.55f);
    palette.setColor(QPalette::Inactive, QPalette::Highlight, dimmed);
    palette.setColor(QPalette::Inactive, QPalette::HighlightedText, Qt::white);

    return palette;
}

QString applicationStyleSheet()
{
    const QString hex     = accent().name();
    const QString hover   = accentHover().name();
    const QString rgb     = rgbList(accent());

    return QStringLiteral(R"(
        /* --- volume sliders --- */
        /* Translucent grey rather than palette(alternate-base): in a dark
           theme that one almost matches the background, and the unfilled
           part of the groove vanished — the slider looked cut off. */
        QSlider::groove:horizontal {
            height: 5px;
            border-radius: 2px;
            background: rgba(128, 128, 128, 0.35);
        }
        QSlider::sub-page:horizontal {
            height: 5px;
            border-radius: 2px;
            background: %1;
        }
        QSlider::handle:horizontal {
            width: 14px;
            height: 14px;
            margin: -5px 0;
            border-radius: 7px;
            background: %2;
        }
        QSlider::handle:horizontal:hover   { background: %2; }
        QSlider::handle:horizontal:pressed { background: %1; }

        /* --- the search field --- */
        QLineEdit {
            border: 1px solid palette(mid);
            border-radius: 8px;
            padding: 5px 8px;
            selection-background-color: %1;
        }
        QLineEdit:hover { border-color: rgba(%3, 0.6); }
        QLineEdit:focus { border-color: %1; }

        /* --- toolbar buttons ---
           Hovering is painted with the accent rather than
           palette(alternate-base): in a dark theme that one is
           indistinguishable from the background, and the buttons looked
           dead — no way to tell whether they press at all. */
        QToolButton {
            border: none;
            border-radius: 6px;
            padding: 4px;
        }
        QToolButton:hover   { background: rgba(%3, 0.30); }
        QToolButton:pressed { background: rgba(%3, 0.55); }
        QToolButton:checked { background: rgba(%3, 0.45); }

        /* Check boxes are deliberately left alone.
           Give ::indicator so much as one property and Qt stops drawing
           it itself, and you have to supply a tick of your own. Without
           one we got an invisible square when unchecked and an empty
           violet one when checked. The system check box already takes the
           theme colours and looks right. */

        /* --- the sound list --- */
        QListView {
            border: none;
            background: palette(base);
            outline: none;
        }

        /* --- the red button ---
           The one place where the colour does not follow the scheme, and
           that is deliberate: it has to look like something you do not
           press idly, in every scheme. */
        QToolButton#nuclearButton {
            font-size: 18px;
            padding: 2px 8px;
            border-radius: 8px;
            border: 1px solid #7A2020;
            color: #E06060;
            background: transparent;
        }
        QToolButton#nuclearButton:hover {
            border-color: #C03030;
            color: #FF7070;
            background: rgba(200, 40, 40, 0.20);
        }
        QToolButton#nuclearButton:checked {
            background: #C0392B;
            border-color: #FF6B6B;
            color: #FFFFFF;
        }
    )").arg(hex, hover, rgb);
}

} // namespace Theme
} // namespace sp
