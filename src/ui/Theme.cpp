#include "ui/Theme.h"

#include "ui/Icons.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFontDatabase>
#include <QPalette>
#include <QSaveFile>
#include <QStandardPaths>
#include <QStyle>
#include <QStyleFactory>
#include <QWidget>

namespace sp {
namespace Theme {
namespace {

QColor c(const char *hex) { return QColor(QLatin1String(hex)); }

/// The looks. Worked out rather than picked: in a scale where equal steps look
/// equal, so that every one of them has the same distance between its layers,
/// and with every pair of colours that meet checked for contrast. The first set
/// differed by a tint one had to look for, and its owner said that the themes
/// change next to nothing.
const QList<Look> &allLooks()
{
    static const QList<Look> list = {
        {"graphite", QT_TRANSLATE_NOOP("Theme", "Graphite"), true,
         c("#212328"), c("#18191E"), c("#35363C"), c("#4A4B52"), c("#46474D"),
         c("#F1F3FA"), c("#BCBDC1"), c("#0D0E12"), c("#3E3F45"), c("#595A61"), c("#2C2D33"),
         c("#8F9BFF"), c("#120D05"), c("#E6E7EF"), c("#0C0D10"), c("#7FDB94"), c("#06200E"),
         {c("#8AC3FE"), c("#C9ADFD"), c("#FFA191"), c("#DDB961"),
          c("#92D18B"), c("#51D5CE"), c("#F69FC8"), c("#F5AB71")}},
        {"black", QT_TRANSLATE_NOOP("Theme", "Black"), true,
         c("#060607"), c("#020202"), c("#161618"), c("#28292B"), c("#252527"),
         c("#F3F3F6"), c("#BDBDBF"), c("#000000"), c("#1E1E20"), c("#363639"), c("#0E0E10"),
         c("#FFD23F"), c("#120D05"), c("#E7E7EA"), c("#0D0D0E"), c("#7FDB94"), c("#06200E"),
         {c("#8AC3FE"), c("#C9ADFD"), c("#FFA191"), c("#DDB961"),
          c("#92D18B"), c("#51D5CE"), c("#F69FC8"), c("#F5AB71")}},
        {"pine", QT_TRANSLATE_NOOP("Theme", "Pine"), true,
         c("#042A1B"), c("#002012"), c("#183F2E"), c("#2C5542"), c("#2E503F"),
         c("#EDF6F1"), c("#AEC4B8"), c("#001408"), c("#244837"), c("#3F6452"), c("#0E3625"),
         c("#F6BC45"), c("#120D05"), c("#E0EBE5"), c("#011109"), c("#7FDB94"), c("#06200E"),
         {c("#8AC3FE"), c("#C9ADFD"), c("#FFA191"), c("#DDB961"),
          c("#92D18B"), c("#51D5CE"), c("#F69FC8"), c("#F5AB71")}},
        {"night", QT_TRANSLATE_NOOP("Theme", "Night"), true,
         c("#091F4C"), c("#03163F"), c("#1B3466"), c("#2D4A80"), c("#2E4775"),
         c("#EFF4FC"), c("#AEBEDC"), c("#000930"), c("#253E6E"), c("#3F5A8C"), c("#122B5B"),
         c("#6DB9FF"), c("#120D05"), c("#E2E8F2"), c("#030C23"), c("#7FDB94"), c("#06200E"),
         {c("#8AC3FE"), c("#C9ADFD"), c("#FFA191"), c("#DDB961"),
          c("#92D18B"), c("#51D5CE"), c("#F69FC8"), c("#F5AB71")}},
        {"plum", QT_TRANSLATE_NOOP("Theme", "Plum"), true,
         c("#30143F"), c("#250B33"), c("#452856"), c("#5C3C6F"), c("#563B66"),
         c("#F6F1F9"), c("#C8B6D3"), c("#190225"), c("#4E325F"), c("#6A4D7C"), c("#3C1E4C"),
         c("#DE9BFF"), c("#120D05"), c("#EBE5EF"), c("#14061C"), c("#7FDB94"), c("#06200E"),
         {c("#8AC3FE"), c("#C9ADFD"), c("#FFA191"), c("#DDB961"),
          c("#92D18B"), c("#51D5CE"), c("#F69FC8"), c("#F5AB71")}},
        {"cherry", QT_TRANSLATE_NOOP("Theme", "Cherry"), true,
         c("#400E19"), c("#340510"), c("#59222B"), c("#73363F"), c("#69363D"),
         c("#FBF0F1"), c("#D8B3B6"), c("#250006"), c("#622C35"), c("#80474F"), c("#4F1823"),
         c("#FF8FA0"), c("#120D05"), c("#F2E4E5"), c("#1D0408"), c("#7FDB94"), c("#06200E"),
         {c("#8AC3FE"), c("#C9ADFD"), c("#FFA191"), c("#DDB961"),
          c("#92D18B"), c("#51D5CE"), c("#F69FC8"), c("#F5AB71")}},
        {"ocean", QT_TRANSLATE_NOOP("Theme", "Ocean"), true,
         c("#002831"), c("#001E25"), c("#013E49"), c("#1A5461"), c("#204F5A"),
         c("#EBF6F8"), c("#A8C3CA"), c("#001218"), c("#134752"), c("#32636E"), c("#00343F"),
         c("#4FE0E6"), c("#120D05"), c("#DDEBEE"), c("#001116"), c("#7FDB94"), c("#06200E"),
         {c("#8AC3FE"), c("#C9ADFD"), c("#FFA191"), c("#DDB961"),
          c("#92D18B"), c("#51D5CE"), c("#F69FC8"), c("#F5AB71")}},
        {"cocoa", QT_TRANSLATE_NOOP("Theme", "Cocoa"), true,
         c("#321D10"), c("#271408"), c("#483022"), c("#5F4535"), c("#594235"),
         c("#FAF1EC"), c("#CABAB1"), c("#1A0902"), c("#513A2C"), c("#6D5546"), c("#3F281A"),
         c("#FFB066"), c("#120D05"), c("#F1E5DF"), c("#150A05"), c("#7FDB94"), c("#06200E"),
         {c("#8AC3FE"), c("#C9ADFD"), c("#FFA191"), c("#DDB961"),
          c("#92D18B"), c("#51D5CE"), c("#F69FC8"), c("#F5AB71")}},
        {"day", QT_TRANSLATE_NOOP("Theme", "Day"), false,
         c("#ECF1F5"), c("#D9E1E9"), c("#FFFFFF"), c("#E2E9EF"), c("#C5CBD3"),
         c("#1C2023"), c("#53595F"), c("#F8FAFC"), c("#CCD2D7"), c("#B1B8C0"), c("#FFFFFF"),
         c("#2563EB"), c("#FFFFFF"), c("#B8BEC6"), c("#0F171F"), c("#4FB969"), c("#041A0A"),
         {c("#196CB3"), c("#7653AA"), c("#A94437"), c("#836400"),
          c("#337B2C"), c("#0D7974"), c("#A04374"), c("#9C5304")}},
        {"lavender", QT_TRANSLATE_NOOP("Theme", "Lavender"), false,
         c("#F2EDFD"), c("#E4D9FC"), c("#FFFFFF"), c("#EBE3FE"), c("#CEC5E3"),
         c("#211C2B"), c("#5C536D"), c("#FBF9FF"), c("#D4CCE4"), c("#BCB1D2"), c("#FFFFFF"),
         c("#7C3AED"), c("#FFFFFF"), c("#C2B8D6"), c("#17141E"), c("#4FB969"), c("#041A0A"),
         {c("#196CB3"), c("#7653AA"), c("#A94437"), c("#836400"),
          c("#337B2C"), c("#0D7974"), c("#A04374"), c("#9C5304")}},
        {"mint", QT_TRANSLATE_NOOP("Theme", "Mint"), false,
         c("#E0F6EC"), c("#C2EBD7"), c("#FFFFFF"), c("#D0F1E1"), c("#B0D4C3"),
         c("#11241C"), c("#406052"), c("#F3FDF8"), c("#BDD9CB"), c("#9AC2AF"), c("#FFFFFF"),
         c("#0B7A5C"), c("#FFFFFF"), c("#A4C7B7"), c("#0D1914"), c("#4FB969"), c("#041A0A"),
         {c("#196CB3"), c("#7653AA"), c("#A94437"), c("#836400"),
          c("#337B2C"), c("#0D7974"), c("#A04374"), c("#9C5304")}},
        {"peach", QT_TRANSLATE_NOOP("Theme", "Peach"), false,
         c("#FDECE3"), c("#FFD6BE"), c("#FFFFFF"), c("#FDE2D2"), c("#E6C2AD"),
         c("#2B1B12"), c("#6F503E"), c("#FEF9F6"), c("#E7CABA"), c("#D5AE97"), c("#FFFFFF"),
         c("#C2410C"), c("#FFFFFF"), c("#D9B5A1"), c("#1D140E"), c("#4FB969"), c("#041A0A"),
         {c("#196CB3"), c("#7653AA"), c("#A94437"), c("#836400"),
          c("#337B2C"), c("#0D7974"), c("#A04374"), c("#9C5304")}},
    };
    return list;
}

/// The overdrive. Not one of the themes: it cannot be chosen, only brought
/// about.
const Look &nuclearLook()
{
    static const Look look = {"nuclear", "", true,
        c("#2A0605"), c("#1B0403"), c("#470D0A"), c("#661712"), c("#7A1F18"),
        c("#FFF2E6"), c("#F2B3A4"), c("#120202"), c("#5A1712"), c("#7A241C"), c("#380A08"),
        c("#FFE11A"), c("#1A1200"), c("#FFE9DC"), c("#2A0605"), c("#7FDB94"), c("#06200E"),
        {c("#FF7A5C"), c("#FF9A3D"), c("#FF6A6A"), c("#FFB84D"),
         c("#FF8A8A"), c("#FFA27A"), c("#FF7A9A"), c("#FFC266")}};
    return look;
}

QString g_id;
QColor  g_accent;
QColor  g_icon;
bool    g_nuclear = false;
Look    g_look;
bool    g_ready = false;

double light(const QColor &color)
{
    const auto part = [](double v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * part(color.redF()) + 0.7152 * part(color.greenF()) + 0.0722 * part(color.blueF());
}

const Look &base()
{
    for (const Look &look : allLooks()) {
        if (g_id == QLatin1String(look.id)) {
            return look;
        }
    }
    for (const Look &look : allLooks()) {
        if (usualId() == QLatin1String(look.id)) {
            return look;
        }
    }
    return allLooks().first();
}

void compose()
{
    g_look = g_nuclear ? nuclearLook() : base();
    if (!g_nuclear && g_accent.isValid()) {
        // Whatever has been picked has to be seen on a tile and in the
        // timeline, and to be written on.
        g_look.accent = visibleOn(visibleOn(g_accent, g_look.tile, 2.6), g_look.well, 2.6);
        // Halfway between dark and light neither black nor white can be read
        // well. A step to the side, and one of them can.
        for (int step = 0; step < 12 && contrast(inkOn(g_look.accent), g_look.accent) < 4.6; ++step) {
            g_look.accent = mix(g_look.accent, g_look.dark ? QColor(Qt::white) : QColor(Qt::black), 0.03);
        }
        g_look.ink = inkOn(g_look.accent);
    }
    g_ready = true;
}

QString hex(const QColor &color) { return color.name(QColor::HexRgb); }

QString rgb(const QColor &color)
{
    return QStringLiteral("%1,%2,%3").arg(color.red()).arg(color.green()).arg(color.blue());
}

/// The first of these that the system has.
QString firstInstalled(const QStringList &families)
{
    static const QStringList have = QFontDatabase::families();
    for (const QString &family : families) {
        if (have.contains(family)) {
            return family;
        }
    }
    return {};
}

/// The controls that are taken ready-made: text fields, lists, menus, scroll
/// bars, message boxes. Everything the program is recognised by is drawn by
/// its own widgets instead.
QString sheet()
{
    const Look &l = now();
    return QStringLiteral(R"(
        QWidget { color: %1; }
        QLabel#mute { color: %7; }
        QToolTip { background: %2; color: %1; border: 1px solid %3; padding: 5px 8px; }
        QLineEdit, QSpinBox { background: %4; color: %1; border: 1px solid %3;
            border-radius: 6px; padding: 0 10px; min-height: 36px;
            selection-background-color: %5; selection-color: %6; }
        QLineEdit:focus, QSpinBox:focus { border-color: %7; }
        QLineEdit:disabled { color: %7; }
        QSpinBox::up-button, QSpinBox::down-button { width: 0; border: 0; }
        QComboBox { combobox-popup: 0; }
        QMenu { background: %2; border: 1px solid %3; border-radius: 9px; padding: 7px; }
        QMenu::item { min-height: 24px; padding: 6px 26px 6px 12px; border-radius: 6px; }
        QMenu::item:selected { background: %8; }
        QMenu::item:disabled { color: %7; }
        QMenu::separator { height: 1px; background: %3; margin: 6px 8px; }
        QMenu::icon { padding-left: 8px; }
        QMenu::indicator { width: 0; }
        QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; border: 0; }
        QScrollBar:vertical { background: transparent; width: 12px; margin: 0; }
        QScrollBar::handle:vertical { background: %9; min-height: 36px; border-radius: 3px;
            margin: 2px 3px; }
        QScrollBar::handle:vertical:hover { background: %7; }
        QScrollBar::add-line, QScrollBar::sub-line, QScrollBar::add-page, QScrollBar::sub-page {
            background: transparent; height: 0; width: 0; }
        QMessageBox, QInputDialog, QDialog { background: %4; }
        QPushButton { background: %10; border: 0; border-radius: 7px; padding: 0 18px;
            min-height: 36px; }
        QPushButton:hover { background: %8; }
        QPushButton:default { background: %1; color: %4; }
        QAbstractItemView { background: %2; border: 1px solid %3; border-radius: 9px;
            padding: 5px; outline: 0; }
        QAbstractItemView::item { min-height: 34px; padding: 0 8px; border-radius: 6px; color: %1; }
        QAbstractItemView::item:selected, QAbstractItemView::item:hover { background: %8; color: %1; }
    )")
        .arg(hex(l.text), hex(l.popup), hex(l.line), hex(l.side), hex(l.accent), hex(l.ink),
             hex(l.mute), hex(l.hover), hex(l.groove))
        .arg(hex(l.tile));
}

QPalette palette()
{
    const Look &l = now();
    QPalette p;
    p.setColor(QPalette::Window, l.side);
    p.setColor(QPalette::WindowText, l.text);
    p.setColor(QPalette::Base, l.ground);
    p.setColor(QPalette::AlternateBase, l.tile);
    p.setColor(QPalette::Text, l.text);
    p.setColor(QPalette::PlaceholderText, l.mute);
    p.setColor(QPalette::Button, l.tile);
    p.setColor(QPalette::ButtonText, l.text);
    p.setColor(QPalette::BrightText, l.text);
    p.setColor(QPalette::ToolTipBase, l.popup);
    p.setColor(QPalette::ToolTipText, l.text);
    p.setColor(QPalette::Highlight, l.accent);
    p.setColor(QPalette::HighlightedText, l.ink);
    p.setColor(QPalette::Link, l.text);
    p.setColor(QPalette::Mid, l.line);
    p.setColor(QPalette::Dark, l.ground);
    p.setColor(QPalette::Shadow, l.well);
    p.setColor(QPalette::Accent, l.accent);
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) {
        p.setColor(QPalette::Disabled, role, l.mute);
    }
    return p;
}

/// Tell the window manager which colours the title bar should have.
///
/// The bar itself stays the desktop's: its buttons, its snapping, its menu are
/// what a person is used to, and drawing one's own breaks all of it. But a
/// grey strip from another program on top of the window is the first thing
/// one sees. KWin reads the colours from a scheme file named in this property.
void paintTitleBar(QApplication &app)
{
    const Look &l = now();
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation)
                      + QStringLiteral("/pipecast");
    QDir().mkpath(dir);
    // A name of its own per look and accent: the property has to change for
    // anyone to notice that the colours have.
    const QString name = QStringLiteral("%1-%2.colors").arg(QLatin1String(l.id), l.accent.name().mid(1));
    const QString path = dir + QLatin1Char('/') + name;
    for (const QString &old : QDir(dir).entryList({QStringLiteral("*.colors")}, QDir::Files)) {
        if (old != name) {
            QFile::remove(dir + QLatin1Char('/') + old);
        }
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        return;
    }
    const auto set = [&file](const char *group, const QColor &back, const QColor &front,
                             const QColor &quiet, const Look &look) {
        file.write(QStringLiteral("[Colors:%1]\nBackgroundNormal=%2\nBackgroundAlternate=%2\n"
                                  "ForegroundNormal=%3\nForegroundInactive=%4\n"
                                  "DecorationFocus=%5\nDecorationHover=%5\n\n")
                       .arg(QLatin1String(group), rgb(back), rgb(front), rgb(quiet),
                            rgb(look.accent)).toUtf8());
    };
    file.write(QStringLiteral("[General]\nName=Pipecast %1\nColorScheme=Pipecast%1\n\n")
                   .arg(QLatin1String(l.id)).toUtf8());
    set("Window", l.side, l.text, l.mute, l);
    set("Header", l.side, l.text, l.mute, l);
    set("View", l.ground, l.text, l.mute, l);
    set("Button", l.tile, l.text, l.mute, l);
    set("Tooltip", l.popup, l.text, l.mute, l);
    set("Complementary", l.side, l.text, l.mute, l);
    set("Selection", l.accent, l.ink, l.ink, l);
    file.write(QStringLiteral("[WM]\nactiveBackground=%1\nactiveForeground=%2\nactiveBlend=%1\n"
                              "inactiveBackground=%1\ninactiveForeground=%3\ninactiveBlend=%1\n")
                   .arg(rgb(l.side), rgb(l.text), rgb(l.mute)).toUtf8());
    if (file.commit()) {
        app.setProperty("KDE_COLOR_SCHEME_PATH", path);
    }
}

} // namespace

const QList<Look> &looks() { return allLooks(); }

const Look &now()
{
    if (!g_ready) {
        compose();
    }
    return g_look;
}

QString usualId() { return QStringLiteral("pine"); }
QString currentId() { return QLatin1String(base().id); }
void set(const QString &id) { g_id = id; compose(); }
void setAccent(const QColor &color) { g_accent = color; compose(); }
QColor chosenAccent() { return g_accent; }
QColor themeAccent() { return base().accent; }
QColor usualAccent()
{
    for (const Look &look : allLooks()) {
        if (usualId() == QLatin1String(look.id)) {
            return look.accent;
        }
    }
    return allLooks().first().accent;
}
void setIconColour(const QColor &color) { g_icon = color; }
QColor chosenIconColour() { return g_icon; }
QColor iconColour() { return g_nuclear || !g_icon.isValid() ? now().accent : g_icon; }
void setNuclear(bool on) { g_nuclear = on; compose(); }
bool nuclear() { return g_nuclear; }

double contrast(const QColor &a, const QColor &b)
{
    const double x = light(a);
    const double y = light(b);
    return (std::max(x, y) + 0.05) / (std::min(x, y) + 0.05);
}

QColor inkOn(const QColor &ground)
{
    const QColor dark(0x12, 0x0D, 0x05);
    return contrast(dark, ground) >= contrast(Qt::white, ground) ? dark : QColor(Qt::white);
}

QColor visibleOn(const QColor &color, const QColor &ground, double least)
{
    const bool lighter = light(ground) < 0.35;
    QColor result = color;
    for (int step = 1; step <= 40 && contrast(result, ground) < least; ++step) {
        result = mix(color, lighter ? QColor(Qt::white) : QColor(Qt::black), step / 40.0);
    }
    return result;
}

QColor dangerText() { return now().dark ? c("#F3A19C") : c("#A92A25"); }

QColor hue(int index)
{
    const auto &hues = now().hues;
    return hues[size_t(std::max(0, index)) % hues.size()];
}

bool hasOwnFont()
{
    return !firstInstalled({QStringLiteral("Fira Sans Condensed")}).isEmpty();
}

QFont text(int px, int weight)
{
    static const QString family = firstInstalled(
        {QStringLiteral("Fira Sans"), QStringLiteral("Noto Sans"), QStringLiteral("Open Sans")});
    QFont font(family.isEmpty() ? QApplication::font().family() : family);
    font.setPixelSize(px);
    font.setWeight(QFont::Weight(weight));
    return font;
}

QFont title(int px, int weight)
{
    static const QString own = firstInstalled({QStringLiteral("Fira Sans Condensed")});
    if (!own.isEmpty()) {
        QFont font(own);
        font.setPixelSize(px);
        font.setWeight(QFont::Weight(weight));
        return font;
    }
    // Without the typeface the design was drawn with, a condensed cut of
    // whatever is there: names have to fit where they were planned to.
    static const QString other = firstInstalled(
        {QStringLiteral("Open Sans"), QStringLiteral("Noto Sans"), QStringLiteral("DejaVu Sans")});
    QFont font(other.isEmpty() ? QApplication::font().family() : other);
    font.setPixelSize(px);
    font.setWeight(QFont::Weight(weight));
    font.setStretch(QFont::Condensed);
    return font;
}

void apply(QApplication &app)
{
    // Fusion underneath whatever the desktop uses: it takes its colours from
    // the palette to the last pixel, while others mix in their own.
    if (app.style()->name() != QLatin1String("fusion")) {
        QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    }
    paintTitleBar(app);
    QApplication::setPalette(palette());
    QApplication::setFont(text(15));
    app.setStyleSheet(sheet());
    // In the title bar and in the task bar, and there it has to be the same
    // mark as in the window underneath.
    QApplication::setWindowIcon(Icons::windowIcon());
    repaint();
}

void repaint()
{
    Q_EMIT notifier()->changed();
    for (QWidget *widget : QApplication::allWidgets()) {
        widget->update();
    }
}

QColor mix(const QColor &from, const QColor &to, qreal amount)
{
    const auto part = float(std::clamp(amount, qreal(0), qreal(1)));
    const auto between = [part](float a, float b) { return a + (b - a) * part; };
    return QColor::fromRgbF(between(from.redF(), to.redF()), between(from.greenF(), to.greenF()),
                            between(from.blueF(), to.blueF()), between(from.alphaF(), to.alphaF()));
}

QColor faded(const QColor &color, qreal alpha)
{
    QColor result = color;
    result.setAlphaF(float(color.alphaF() * std::clamp(alpha, qreal(0), qreal(1))));
    return result;
}

Notifier *notifier()
{
    static Notifier instance;
    return &instance;
}

} // namespace Theme
} // namespace sp
