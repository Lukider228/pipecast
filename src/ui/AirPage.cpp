#include "ui/AirPage.h"

#include "audio/BroadcastRouter.h"
#include "ui/Controls.h"
#include "ui/Theme.h"

#include <QHBoxLayout>
#include <QPainter>
#include <QScrollArea>
#include <QSet>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace sp {
namespace {

/// The programs people talk through. Only what is known for certain: which
/// program carries a conversation is written nowhere, but these do nothing
/// else.
bool carriesTalk(const QString &key)
{
    static const QStringList talkers = {
        QStringLiteral("discord"), QStringLiteral("vesktop"), QStringLiteral("webcord"),
        QStringLiteral("webrtc"), QStringLiteral("teamspeak"), QStringLiteral("mumble"),
        QStringLiteral("zoom")};
    return std::any_of(talkers.begin(), talkers.end(), [&key](const QString &name) {
        return key.contains(name, Qt::CaseInsensitive);
    });
}

/// The icon the program has in the menu, found by its name. A list of icons is
/// read at a glance, a list of names is not.
QIcon iconOf(const QString &key)
{
    const QString name = key.toLower();
    for (const QString &guess : {name, QString(name).replace(QLatin1Char(' '), QLatin1Char('-')),
                                 name.section(QLatin1Char(' '), 0, 0)}) {
        // By asking for it rather than by hasThemeIcon(): most programs put
        // their icon into the common set every theme falls back to.
        if (!QIcon::fromTheme(guess).isNull()) {
            return QIcon::fromTheme(guess);
        }
    }
    return {};
}

} // namespace

/// One program. The whole row is the switch: aiming for a small one in a list
/// is awkward.
class SourceRow : public QAbstractButton {
public:
    SourceRow(const QString &key, QWidget *parent)
        : QAbstractButton(parent), key(key), m_icon(iconOf(key))
    {
        setCheckable(true);
        setText(key);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setFixedHeight(52);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(this, &QAbstractButton::toggled, this, [this](bool on) { m_on.to(on ? 1 : 0); });
        m_shown.jump(0);
        m_shown.to(1);
    }
    const QString key;
    void setNote(const QString &note) { if (m_note != note) { m_note = note; update(); } }

protected:
    void showEvent(QShowEvent *) override { if (m_shown.value() < 1) { m_shown.jump(0); m_shown.to(1); } }
    void enterEvent(QEnterEvent *event) override { m_hover.to(1); QAbstractButton::enterEvent(event); }
    void leaveEvent(QEvent *event) override { m_hover.to(0); QAbstractButton::leaveEvent(event); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setOpacity(m_shown.value());
        const Look &l = Theme::now();
        const QColor idle = Theme::mix(l.tile, l.hover, m_hover.value());
        Draw::round(painter, rect(), 7, Theme::mix(idle, l.air, m_on.value() * 0.16));

        const QRect icon(14, (height() - 26) / 2, 26, 26);
        if (m_icon.isNull()) {
            Icons::paint(painter, Icon::Note, QRectF(icon).adjusted(2, 2, -2, -2), l.mute);
        } else {
            m_icon.paint(&painter, icon);
        }
        const QFont font = Theme::text(17, 500);
        painter.setFont(font);
        painter.setPen(l.text);
        const QRect name(54, 0, width() - 54 - 78, height());
        painter.drawText(name, Qt::AlignLeft | Qt::AlignVCenter,
                         QFontMetrics(font).elidedText(text(), Qt::ElideRight, name.width()));
        painter.setFont(Theme::text(14));
        painter.setPen(l.mute);
        painter.drawText(name, Qt::AlignRight | Qt::AlignVCenter, m_note);
        Switch::paint(painter, QRectF(width() - 60, (height() - 26) / 2, 46, 26), m_on.value(), true);
        if (hasFocus()) {
            Draw::focus(painter, rect(), 7);
        }
    }

private:
    QIcon   m_icon;
    QString m_note;
    Motion  m_on{this, 160};
    Motion  m_hover{this};
    Motion  m_shown{this, 180};
};

// ---------------------------------------------------------------------------

AirPage::AirPage(BroadcastRouter *router, QWidget *parent)
    : QWidget(parent)
    , m_router(router)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 14, 0, 0);
    root->setSpacing(0);

    auto *top = new QHBoxLayout;
    top->setContentsMargins(16, 0, 16, 0);
    top->setSpacing(10);
    auto *title = new Label(tr("What else the others hear"), this);
    title->setFont(Theme::title(23));
    top->addWidget(title, 1);
    m_stop = new Button(tr("Switch everything off"), this);
    // It has a place whether it is there or not: the rows below must not move
    // under the hand that has just pressed one.
    QSizePolicy keep = m_stop->sizePolicy();
    keep.setRetainSizeWhenHidden(true);
    m_stop->setSizePolicy(keep);
    m_stop->hide();
    connect(m_stop, &QAbstractButton::clicked, this, [this] { m_router->setEnabled(false); });
    top->addWidget(m_stop);
    root->addLayout(top);

    m_note = new Label({}, this);
    m_note->setFont(Theme::text(16));
    auto *note = new QHBoxLayout;
    note->setContentsMargins(16, 2, 16, 14);
    note->addWidget(m_note, 1);
    root->addLayout(note);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *body = new QWidget(scroll);
    scroll->setWidget(body);
    root->addWidget(scroll, 1);
    auto *inside = new QVBoxLayout(body);
    inside->setContentsMargins(16, 0, 16, 12);
    m_list = new QVBoxLayout;
    m_list->setSpacing(4);
    inside->addLayout(m_list);
    m_empty = new Label(tr("Nothing is playing now. Start some music or a video, and it will be here"), body);
    m_empty->setColor([] { return Theme::now().mute; });
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setFixedHeight(120);
    inside->addWidget(m_empty);
    inside->addStretch(1);

    // Below the list and always in one place. How loud it is at this moment
    // runs inside the slider: that is what it is being turned by.
    auto *foot = new QHBoxLayout;
    foot->setContentsMargins(16, 10, 16, 14);
    foot->setSpacing(14);
    auto *caption = new Label(tr("Volume of the programs"), this);
    caption->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    foot->addWidget(caption);
    m_level = new Slider(0, 150, BroadcastRouter::kDefaultLevel, tr("Volume of the programs"), this);
    m_level->setToolTip(tr("How loud the others hear them. Your own speakers do not change"));
    m_level->setValue(m_router->level());
    foot->addWidget(m_level, 1);
    m_levelText = new Label({}, this);
    m_levelText->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_levelText->setFixedWidth(50);
    foot->addWidget(m_levelText);
    root->addLayout(foot);

    connect(m_level, &QAbstractSlider::valueChanged, this, [this](int percent) {
        m_router->setLevel(percent);
        refresh();
    });
    connect(m_router, &BroadcastRouter::appsChanged, this, &AirPage::refresh);
    connect(m_router, &BroadcastRouter::enabledChanged, this, &AirPage::refresh);
    connect(m_router, &BroadcastRouter::levelChanged, m_level, &Slider::setLevel);
    refresh();
}

void AirPage::refresh()
{
    const QList<AudioApp> apps = m_router->apps();
    QSet<QString> present;
    for (const AudioApp &app : apps) {
        present.insert(app.key);
        SourceRow *row = m_rows.value(app.key);
        if (!row) {
            // A row is made once and lives while the program is sounding.
            // Rebuilding the list at every change replaced the widgets right
            // under the cursor, and presses landed in the wrong place.
            row = new SourceRow(app.key, this);
            connect(row, &QAbstractButton::clicked, this, [this, row](bool on) {
                // Not from inside the press: a program that has gone silent
                // takes its row away with it.
                QTimer::singleShot(0, this, [this, key = row->key, on] { m_router->setOnAir(key, on); });
            });
            m_rows.insert(app.key, row);
            m_list->addWidget(row);
        }
        row->setNote(carriesTalk(app.key) ? tr("they would hear themselves")
                     : app.streams == 0   ? tr("silent just now") : QString());
        // Only clicked() is listened to, so this moves the switch and nothing
        // else.
        row->setChecked(m_router->isOnAir(app.key));
    }
    for (auto it = m_rows.begin(); it != m_rows.end();) {
        if (present.contains(it.key())) {
            ++it;
            continue;
        }
        it.value()->hide();
        it.value()->deleteLater();
        it = m_rows.erase(it);
    }
    m_empty->setVisible(apps.isEmpty());

    const QStringList heard = m_router->onAir();
    if (heard.isEmpty()) {
        m_note->setText(tr("Switch a program on, and they hear it together with your voice"));
        m_note->setColor([] { return Theme::now().mute; });
        m_level->setLevel(-1);
    } else {
        m_note->setText(tr("They hear: %1").arg(heard.join(QStringLiteral(", "))));
        m_note->setColor([] { return Theme::now().air; });
    }
    m_stop->setVisible(!heard.isEmpty());
    m_levelText->setText(QStringLiteral("%1 %").arg(m_level->value()));
}

void AirPage::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(QRect(16, m_level->geometry().top() - 14, width() - 32, 1), Theme::now().line);
}

} // namespace sp
