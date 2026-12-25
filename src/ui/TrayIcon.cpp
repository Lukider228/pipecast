#include "ui/TrayIcon.h"

#include <QAction>
#include <QIcon>
#include <QMenu>
#include <QPainter>
#include <QSystemTrayIcon>

namespace sp {
namespace {

QIcon baseIcon()
{
    // The second name is for a copy run from the build folder, with its own
    // icon not installed yet: an empty icon would be an invisible one.
    return QIcon::fromTheme(QStringLiteral("pipecast"),
                            QIcon::fromTheme(QStringLiteral("audio-input-microphone")));
}

/// The same icon with a green dot — the same green as the lamp on the relay
/// page.
QIcon onAirIcon()
{
    QIcon result;
    for (const int size : {16, 22, 24, 32, 48, 64}) {
        QPixmap pixmap = baseIcon().pixmap(QSize(size, size), 1.0);
        if (pixmap.isNull()) {
            continue;
        }
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);

        const qreal dot = size * 0.46;
        const QRectF where(size - dot, size - dot, dot, dot);

        // A gap around the dot, so it does not merge with the icon under it.
        painter.setCompositionMode(QPainter::CompositionMode_Clear);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        painter.drawEllipse(where.adjusted(-size * 0.06, -size * 0.06, 0, 0));

        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        painter.setBrush(QColor(0x2E, 0xCC, 0x71));
        painter.drawEllipse(where);
        painter.end();
        result.addPixmap(pixmap);
    }
    return result.isNull() ? baseIcon() : result;
}

} // namespace

TrayIcon::TrayIcon(QObject *parent)
    : QObject(parent)
    , m_icon(new QSystemTrayIcon(this))
    , m_menu(new QMenu)
{
    auto add = [this](const QString &text, const char *icon, void (TrayIcon::*signal)()) {
        QAction *action = m_menu->addAction(QIcon::fromTheme(QLatin1String(icon)), text);
        connect(action, &QAction::triggered, this, signal);
        return action;
    };

    add(tr("Open Pipecast"), "pipecast", &TrayIcon::openRequested);
    m_menu->addSeparator();

    add(tr("Stop everything"), "media-playback-stop", &TrayIcon::stopRequested);
    m_relay = m_menu->addAction(tr("Relay on air"));
    m_relay->setCheckable(true);
    connect(m_relay, &QAction::triggered, this, &TrayIcon::relayRequested);
    m_menu->addSeparator();

    add(tr("Sound catalog"), "internet-web-browser", &TrayIcon::catalogRequested);
    add(tr("Settings"), "configure", &TrayIcon::settingsRequested);
    add(tr("Check for updates"), "update-none", &TrayIcon::updateCheckRequested);
    m_menu->addSeparator();

    add(tr("Quit"), "application-exit", &TrayIcon::quitRequested);

    m_icon->setContextMenu(m_menu);
    connect(m_icon, &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger) {
            Q_EMIT toggleRequested();
        }
    });

    setOnAir(false);
    m_icon->show();
}

TrayIcon::~TrayIcon()
{
    m_icon->hide();
    delete m_menu; // a menu needs a widget for a parent, and there is none here
}

bool TrayIcon::isAvailable()
{
    return QSystemTrayIcon::isSystemTrayAvailable();
}

void TrayIcon::setOnAir(bool on)
{
    // Also after a refusal: the menu has ticked the item by itself already.
    m_relay->setChecked(on);
    m_icon->setIcon(on ? onAirIcon() : baseIcon());
    m_icon->setToolTip(on ? tr("Pipecast — the relay is on air") : tr("Pipecast"));
}

void TrayIcon::showNotice(const QString &title, const QString &text)
{
    m_icon->showMessage(title, text, baseIcon());
}

} // namespace sp
