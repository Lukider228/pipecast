#include "ui/AirPage.h"

#include "audio/BroadcastRouter.h"
#include "ui/Controls.h"
#include "ui/Equalizer.h"
#include "ui/Frames.h"
#include "ui/Theme.h"

#include <QLabel>
#include <QPainter>
#include <QScrollArea>
#include <QSet>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <vector>

namespace sp {
namespace {

constexpr int kEmpty = 96; ///< the height of "nothing is playing"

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
    void setNote(const QString &note)
    {
        if (m_note != note) {
            m_note = note;
            setAccessibleDescription(note);
            update();
        }
    }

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
        // The name gives way to the note: a long one used to run right through it.
        const QFont small = Theme::text(14);
        const int note = m_note.isEmpty() ? 0 : QFontMetrics(small).horizontalAdvance(m_note) + 14;
        painter.drawText(name, Qt::AlignLeft | Qt::AlignVCenter,
                         QFontMetrics(font).elidedText(text(), Qt::ElideRight, name.width() - note));
        painter.setFont(small);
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
    m_title = new Label(tr("What else the others hear"), this);
    m_title->setFont(Theme::title(23));
    m_stop = new Button(tr("Switch everything off"), this);
    m_stop->hide();
    connect(m_stop, &QAbstractButton::clicked, this, [this] { m_router->setEnabled(false); });
    m_note = new Label({}, this);
    m_note->setFont(Theme::text(16));

    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *body = new QWidget(m_scroll);
    m_scroll->setWidget(body);
    auto *inside = new QVBoxLayout(body);
    inside->setContentsMargins(16, 0, 16, 0);
    m_list = new QVBoxLayout;
    m_list->setSpacing(4);
    inside->addLayout(m_list);
    const auto words = [this](const QString &text, int px, QWidget *parent) {
        auto *label = new QLabel(text, parent);
        label->setForegroundRole(QPalette::PlaceholderText);
        label->setFont(Theme::text(px));
        label->setWordWrap(true);
        return label;
    };
    m_empty = words(tr("Nothing is playing now. Start some music or a video, and it will be here"), 16, body);
    m_empty->setAlignment(Qt::AlignCenter);
    m_empty->setFixedHeight(kEmpty);
    inside->addWidget(m_empty);
    inside->addStretch(1);

    m_equalizer = new Equalizer(Equalizer::Kind::Wall, this);

    // In one place whatever is above it. How loud it is at this moment runs
    // inside the slider: that is what it is being turned by.
    m_caption = new Label(tr("Volume of the programs"), this);
    m_level = new Slider(0, 150, BroadcastRouter::kDefaultLevel, tr("Volume of the programs"), this);
    m_level->setValue(m_router->level());
    m_levelText = new Label({}, this);
    m_levelText->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    // Measured rather than believed: at 100 % they get to the last sample what
    // the program sends to one's own headphones. Turned down in the program it
    // is quieter for them too; the volume of the system comes after that, so
    // the words speak of how the program plays and not of how one hears it.
    // Under the overdrive one's own headphones stay as they were, and that has to
    // be said: nothing else would tell how loud it is over there.
    m_about = words({}, 14, this);

    connect(m_level, &QAbstractSlider::valueChanged, this, [this](int percent) {
        m_router->setLevel(percent);
        refresh();
    });
    connect(m_router, &BroadcastRouter::appsChanged, this, &AirPage::refresh);
    connect(m_router, &BroadcastRouter::enabledChanged, this, &AirPage::refresh);
    connect(m_router, &BroadcastRouter::levelChanged, this, [this](float level) {
        if (!m_router->isEnabled()) {
            return;
        }
        // Up at once, down in its own time: the eye wants to follow it.
        const auto n = float(Frames::sixtieths());
        m_loud = std::max(level, m_loud - 0.03f * n);
        m_level->setLevel(m_loud);
        std::vector<float> heard(Spectrum::kFrames);
        m_router->lastHeard(heard.data(), Spectrum::kFrames);
        m_equalizer->feed(heard.data(), n);
    });
    refresh();
}

void AirPage::resizeEvent(QResizeEvent *) { arrange(); }

void AirPage::arrange()
{
    constexpr int edge = 16;
    const bool wide = width() >= 1000;
    m_column = wide ? std::clamp(width() * 34 / 100, 440, 600) : width() - edge * 2;

    const int stop = m_stop->sizeHint().width();
    m_title->setGeometry(edge, 14, m_column - stop - 10, 40);
    m_stop->setGeometry(edge + m_column - stop, 14, stop, 40);
    m_note->setGeometry(edge, 55, m_column, 24);
    const int top = 92;

    const int about = m_about->heightForWidth(m_column);
    const int foot = height() - 14 - about - 30 - 26;
    m_caption->setGeometry(edge, foot, m_column - 64, 24);
    m_levelText->setGeometry(edge + m_column - 60, foot, 60, 24);
    m_level->setGeometry(edge, foot + 26, m_column, 26);
    m_about->setGeometry(edge, foot + 56, m_column, about);
    m_line = foot - 12;

    const int room = m_line - 12 - top;
    if (wide) {
        m_scroll->setGeometry(0, top, m_column + edge * 2, room);
        const int left = m_column + edge * 2 + 8;
        m_equalizer->setGeometry(left, edge, width() - left - edge, height() - edge * 2);
        m_equalizer->show();
    } else {
        // The list comes first; the lamps get what it leaves, and nothing at all
        // in a window with no room for them.
        const int list = m_rows.isEmpty() ? kEmpty : int(m_rows.size()) * 56 - 4;
        int lamps = std::min(room - list - 12, 300);
        if (lamps < 90) {
            lamps = room >= 90 + 12 + 108 ? 90 : 0;
        }
        m_scroll->setGeometry(0, top, width(), room - (lamps ? lamps + 12 : 0));
        m_equalizer->setGeometry(edge, m_line - 12 - lamps, m_column, lamps);
        m_equalizer->setVisible(lamps > 0);
    }
    update();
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
                     : app.streams == 0   ? tr("silent just now")
                     : app.shared         ? tr("heard with the screen already") : QString());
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
        m_loud = 0;
        m_level->setLevel(-1);
        m_equalizer->rest();
        m_equalizer->setHint(apps.isEmpty() ? QString() : tr("What they hear will be seen here"));
    } else {
        m_equalizer->setHint({});
        m_note->setText(tr("They hear: %1").arg(heard.join(QStringLiteral(", "))));
        m_note->setColor([] { return Theme::now().air; });
    }
    m_stop->setVisible(!heard.isEmpty());
    m_levelText->setText(QStringLiteral("%1 %").arg(m_level->value()));
    m_about->setText(m_router->boost()
        ? tr("×6 is on: for them the programs are six times louder than for you")
        : tr("Relative to how loud the program plays for you"));
    arrange();
}

void AirPage::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(QRect(16, m_line, m_column, 1), Theme::now().line);
}

} // namespace sp
