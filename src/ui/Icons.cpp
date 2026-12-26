#include "ui/Icons.h"

#include "ui/Theme.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QPainter>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSvgRenderer>
#include <QThreadPool>
#include <QTimer>

namespace sp {
namespace {

/// Drawn on a 20 × 20 grid with one line weight. "C" stands for the colour.
const char *shape(Icon icon)
{
    switch (icon) {
    case Icon::Mic:
        return R"(<path d="M10 2.5a2.5 2.5 0 0 0-2.5 2.5v5a2.5 2.5 0 0 0 5 0V5A2.5 2.5 0 0 0 10 2.5ZM4.5 9.5a5.500 5.500 0 0 0 11 0M10 15v3"/>)";
    case Icon::Plus:
        return R"(<path d="M10 4v12M4 10h12"/>)";
    case Icon::Search:
        return R"(<circle cx="9" cy="9" r="5.500"/><path d="M13 13l4 4"/>)";
    case Icon::Gear:
        return R"(<path d="M8.37 4.12L8.65 2.12L11.35 2.12L11.63 4.12L13.01 4.69L14.62 3.47L16.53 5.38L15.31 6.99L15.88 8.37L17.88 8.65L17.88 11.35L15.88 11.63L15.31 13.01L16.53 14.62L14.62 16.53L13.01 15.31L11.63 15.88L11.35 17.88L8.65 17.88L8.37 15.88L6.99 15.31L5.38 16.53L3.47 14.62L4.69 13.01L4.12 11.63L2.12 11.35L2.12 8.65L4.12 8.37L4.69 6.99L3.47 5.38L5.38 3.47L6.99 4.69Z"/><circle cx="10" cy="10" r="2.600"/>)";
    case Icon::Stop:
        return R"(<rect x="4.500" y="4.500" width="11" height="11" rx="1" fill="C" stroke="none"/>)";
    case Icon::Play:
        return R"(<path d="M6 3.500l11 6.500-11 6.500z" fill="C" stroke="none"/>)";
    case Icon::Pause:
        return R"(<path d="M5 3.500h3.500v13H5zM11.500 3.500H15v13h-3.500z" fill="C" stroke="none"/>)";
    case Icon::Loop:
        return R"(<path d="M4 9.500V8.500a3 3 0 0 1 3-3h8.500M13 3l2.500 2.500L13 8M16 10.500v1a3 3 0 0 1-3 3H4.500M7 17l-2.500-2.500L7 12"/>)";
    case Icon::Ear:
        return R"(<path d="M3.500 12.500V10a6.500 6.500 0 0 1 13 0v2.500M3.500 11.500h3v5h-3zM13.500 11.500h3v5h-3z"/>)";
    case Icon::Say:
        return R"(<path d="M3 4h14v10H9l-4 3.500V14H3zM6.500 8h7M6.500 10.800h4"/>)";
    case Icon::Cast:
        return R"(<path d="M10 11v6M6.700 13.300a4.700 4.700 0 1 1 6.600 0M4.200 15.800a8.200 8.200 0 1 1 11.600 0"/>)";
    case Icon::Volume:
        return R"(<path d="M3 7.500h3L10.500 4v12L6 12.500H3zM13.500 7.500a3.500 3.500 0 0 1 0 5M15.500 5a7 7 0 0 1 0 10"/>)";
    case Icon::Muted:
        return R"(<path d="M3 7.500h3L10.500 4v12L6 12.500H3zM13.500 8l4 4M17.500 8l-4 4"/>)";
    case Icon::Close:
        return R"(<path d="M5 5l10 10M15 5L5 15"/>)";
    case Icon::Down:
        return R"(<path d="M5 8l5 5 5-5"/>)";
    case Icon::Up:
        return R"(<path d="M5 12l5-5 5 5"/>)";
    case Icon::Left:
        return R"(<path d="M12 5l-5 5 5 5"/>)";
    case Icon::Right:
        return R"(<path d="M8 5l5 5-5 5"/>)";
    case Icon::Pen:
        return R"(<path d="M4 16l.700-3.200L13 4.500l2.500 2.500-8.300 8.300z"/>)";
    case Icon::Check:
        return R"(<path d="M4 10.500l4 4 8-9"/>)";
    case Icon::Get:
        return R"(<path d="M10 3v9.500M6 8.800l4 4 4-4M3.500 16.500h13"/>)";
    case Icon::Dots:
        return R"(<circle cx="4.500" cy="10" r="1.500" fill="C" stroke="none"/><circle cx="10" cy="10" r="1.500" fill="C" stroke="none"/><circle cx="15.500" cy="10" r="1.500" fill="C" stroke="none"/>)";
    case Icon::Folder:
        return R"(<path d="M3 5.500h5l1.500 2H17v8.500H3z"/>)";
    case Icon::Trash:
        return R"(<path d="M3.500 5.500h13M8 5.500V3.500h4v2M5 5.500l.800 11h8.400l.800-11M8.500 8.500v5M11.500 8.500v5"/>)";
    case Icon::Key:
        return R"(<path d="M3 5h14v10H3zM6 8.500h.100M10 8.500h.100M14 8.500h.100M6.500 12h7"/>)";
    case Icon::Picture:
        return R"(<path d="M3 4h14v12H3zM3 13.500l4-4 3.500 3.500 2.500-2.500 4 4"/><circle cx="12.800" cy="7.500" r="1.300"/>)";
    case Icon::Unlink:
        return R"(<path d="M9 6l1.500-1.500a3.500 3.500 0 0 1 5 5L14 11M11 14l-1.500 1.500a3.500 3.500 0 0 1-5-5L6 9M7 3.500v2M3.500 7h2M13 16.500v-2M16.500 13h-2"/>)";
    case Icon::Nuke:
        return R"(<circle cx="10" cy="10" r="1.9" fill="C" stroke="none"/><path d="M11.60 12.77L14.35 17.53A8.7 8.7 0 0 1 5.65 17.53L8.40 12.77A3.2 3.2 0 0 0 11.60 12.77ZM6.80 10.00L1.30 10.00A8.7 8.7 0 0 1 5.65 2.47L8.40 7.23A3.2 3.2 0 0 0 6.80 10.00ZM11.60 7.23L14.35 2.47A8.7 8.7 0 0 1 18.70 10.00L13.20 10.00A3.2 3.2 0 0 0 11.60 7.23Z" fill="C" stroke="none"/>)";
    case Icon::Heart:
        return R"(<path d="M10 16.500S3 12.400 3 7.700A3.700 3.700 0 0 1 10 6a3.700 3.700 0 0 1 7 1.700c0 4.700-7 8.800-7 8.800Z"/>)";
    case Icon::Palette:
        return R"(<path d="M10 2.800a7.200 7.200 0 1 0 0 14.400c1.400 0 1.900-.900 1.500-1.900-.500-1.300.200-2.400 1.600-2.400h1.700c1.500 0 2.400-1 2.400-2.900C17.200 6 14 2.800 10 2.800Z"/><circle cx="6.500" cy="9.300" r="1" fill="C" stroke="none"/><circle cx="9" cy="6.200" r="1" fill="C" stroke="none"/><circle cx="13" cy="6.700" r="1" fill="C" stroke="none"/>)";
    case Icon::Note:
        return R"(<path d="M7.500 15V5l8-1.500v9.500"/><circle cx="5.500" cy="15" r="2"/><circle cx="13.500" cy="13" r="2"/>)";
    case Icon::Link:
        return R"(<path d="M8 12l4-4M9 6l1.500-1.500a3.500 3.500 0 0 1 5 5L14 11M11 14l-1.500 1.500a3.500 3.500 0 0 1-5-5L6 9"/>)";
    }
    return "";
}

} // namespace

QPixmap Icons::pixmap(Icon icon, int size, const QColor &color, qreal ratio)
{
    // Rendered once per size and colour: parsing the drawing on every repaint
    // of every tile would cost more than the tiles themselves.
    static QHash<QString, QPixmap> cache;
    const QString key = QStringLiteral("%1/%2/%3/%4")
                            .arg(int(icon)).arg(size).arg(color.rgba(), 8, 16).arg(ratio);
    const auto known = cache.constFind(key);
    if (known != cache.constEnd()) {
        return *known;
    }

    QString svg = QStringLiteral(
        "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 20 20' fill='none' stroke='C' "
        "stroke-width='1.7' stroke-linecap='round' stroke-linejoin='round'>%1</svg>")
                      .arg(QLatin1String(shape(icon)));
    svg.replace(QLatin1String("'C'"), QLatin1Char('\'') + color.name() + QLatin1Char('\''));
    svg.replace(QLatin1String("\"C\""), QLatin1Char('"') + color.name() + QLatin1Char('"'));

    QPixmap pixmap(QSizeF(size * ratio, size * ratio).toSize());
    pixmap.setDevicePixelRatio(ratio);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setOpacity(color.alphaF());
    QSvgRenderer(svg.toUtf8()).render(&painter, QRectF(0, 0, size, size));
    painter.end();

    // Colours in the middle of a fade come and go; they must not pile up.
    if (cache.size() > 600) {
        cache.clear();
    }
    cache.insert(key, pixmap);
    return pixmap;
}

void Icons::paint(QPainter &painter, Icon icon, const QRectF &where, const QColor &color)
{
    painter.drawPixmap(where.topLeft(),
                       pixmap(icon, int(where.width()), color,
                              painter.device()->devicePixelRatioF()));
}

void Icons::logo(QPainter &painter, const QRectF &where)
{
    const qreal side = where.width();
    painter.setPen(Qt::NoPen);
    painter.setBrush(Theme::iconFill(where));
    painter.drawRoundedRect(where, side * 0.2, side * 0.2);
    // Larger where there are only a few pixels to draw it with.
    const qreal mic = side * (side <= 24 ? 0.82 : 0.667);
    paint(painter, Theme::nuclear() ? Icon::Nuke : Icon::Mic,
          QRectF(where.left() + (side - mic) / 2, where.top() + (side - mic) / 2, mic, mic),
          Theme::inkOn(Theme::iconColour()));
}

QIcon Icons::logo()
{
    QIcon result;
    for (const int size : {16, 22, 24, 32, 48, 64, 128, 256}) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        logo(painter, QRectF(0, 0, size, size));
        painter.end();
        result.addPixmap(pixmap);
    }
    return result;
}

QIcon Icons::windowIcon()
{
    QIcon result;
    for (const int size : {16, 20, 22, 24, 32, 48, 64, 128, 256}) {
        QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        logo(painter, QRectF(0, 0, size, size));
        painter.end();
        image = image.convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                const QRgb pixel = image.pixel(x, y);
                if (qAlpha(pixel) < 255) {
                    image.setPixel(x, y, qAlpha(pixel) < 128 ? 0 : qRgba(qRed(pixel), qGreen(pixel), qBlue(pixel), 255));
                }
            }
        }
        result.addPixmap(QPixmap::fromImage(image));
    }
    return result;
}

namespace {

/// The mark in the colours it is to have on the desktop.
struct Mark {
    QColor from;
    QColor to; ///< the same as the first, unless it shines
    QColor ink;

    static Mark now()
    {
        const Look &l = Theme::now();
        const QColor ground = Theme::iconColour();
        const bool shines = l.shines() && !Theme::chosenIconColour().isValid();
        return {shines ? l.from : ground, shines ? l.to : ground, Theme::inkOn(ground)};
    }
};

/// Needs nothing of the window, and can be done in any thread.
void publishAs(const Mark &mark, const QColor &usual)
{
    const QString root = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
                       + QStringLiteral("/icons/hicolor/");

    // The drawing of the mark, once with air around it and once for the sizes
    // where every pixel counts. The same proportions as in data/icons.
    const bool plain = mark.from == mark.to;
    const QString light = QStringLiteral(
        "<linearGradient id='light' gradientUnits='userSpaceOnUse' x1='16' y1='0' x2='240' y2='0'>"
        "<stop offset='0' stop-color='%1'/><stop offset='1' stop-color='%2'/></linearGradient>")
                              .arg(mark.from.name(), mark.to.name());
    const auto drawing = [&](bool small) {
        return QStringLiteral(
            "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 256 256' width='256' height='256'>%10"
            "<rect x='%1' y='%1' width='%2' height='%2' rx='%3' fill='%4'/>"
            "<g transform='translate(%5 %5) scale(%6)' fill='none' stroke='%7' stroke-width='%8' "
            "stroke-linecap='round' stroke-linejoin='round'>%9</g></svg>")
            .arg(small ? 8 : 16).arg(small ? 240 : 224).arg(small ? 48 : 45)
            .arg(plain ? mark.from.name() : QStringLiteral("url(#light)"))
            .arg(small ? 48.0 : 53.33).arg(small ? 8.0 : 7.4667).arg(mark.ink.name()).arg(small ? 2.0 : 1.7)
            .arg(QLatin1String(shape(Icon::Mic)), plain ? QString() : light).toUtf8();
    };
    QFile known(root + QStringLiteral("scalable/apps/pipecast.svg"));
    if (known.open(QIODevice::ReadOnly)) {
        if (known.readAll() == drawing(false)) {
            return;
        }
        known.close();
    } else if (plain && mark.from == usual) {
        return; // the one the package has brought is the same
    }
    const auto put = [&root](const QString &where, const QByteArray &what) {
        const QString path = root + where;
        QDir().mkpath(QFileInfo(path).path());
        QSaveFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(what) == what.size() && file.commit();
    };
    for (const int size : {16, 22, 24, 32, 48, 64, 128, 256}) {
        QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        QSvgRenderer(drawing(size <= 32)).render(&painter, QRectF(0, 0, size, size));
        painter.end();
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, "PNG");
        put(QStringLiteral("%1x%1/apps/pipecast.png").arg(size), png);
    }
    // Last, because it is by this one that we know the rest is done.
    if (!put(QStringLiteral("scalable/apps/pipecast.svg"), drawing(false))) {
        return;
    }
    // A desktop reads its icons once. This is what Plasma itself says to the
    // running programs when another set of icons has been chosen.
    for (const int group : {0, 3}) { // the desktop's, the panel's
        QDBusMessage news = QDBusMessage::createSignal(QStringLiteral("/KIconLoader"),
            QStringLiteral("org.kde.KIconLoader"), QStringLiteral("iconChanged"));
        news << group;
        QDBusConnection::sessionBus().send(news);
    }
}

} // namespace

void Icons::publish()
{
    if (Theme::nuclear()) {
        return; // that passes, and the menu is not to be rewritten for it
    }
    publishAs(Mark::now(), Theme::usualAccent());
}

void Icons::publishSoon()
{
    static QTimer *later = [] {
        auto *timer = new QTimer(qApp);
        auto *aside = new QThreadPool(timer);
        aside->setMaxThreadCount(1); // one after the other, the newest last
        timer->setSingleShot(true);
        timer->setInterval(1500);
        QObject::connect(timer, &QTimer::timeout, timer, [aside] {
            if (Theme::nuclear()) {
                return;
            }
            aside->start([mark = Mark::now(), usual = Theme::usualAccent()] { publishAs(mark, usual); });
        });
        return timer;
    }();
    later->start(); // anew with every change: only the last one counts
}

QIcon Icons::icon(Icon icon, const QColor &color, int size)
{
    QIcon result;
    for (const qreal ratio : {1.0, 2.0}) {
        result.addPixmap(pixmap(icon, size, color, ratio));
    }
    return result;
}

} // namespace sp
