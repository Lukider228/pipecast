#include "ui/PlayerBar.h"

#include "ui/Equalizer.h"
#include "ui/Theme.h"
#include "ui/TimeFormat.h"

#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QSignalBlocker>

namespace sp {
namespace {

constexpr int kHeight = 66;
constexpr int kButton = 46;

} // namespace

/// Lights up while there is something to stop.
class PlayerBar::StopButton : public QAbstractButton {
public:
    explicit StopButton(QWidget *parent) : QAbstractButton(parent)
    {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        connect(this, &QAbstractButton::pressed, this, [this] { press.to(1, 40); });
        connect(this, &QAbstractButton::released, this, [this] { press.to(0); });
    }
    QString key;
    Motion lit{this, 140};
    Motion press{this, 80};

    /// How wide it has to be for the word and the key not to run together.
    static int roomFor(const QString &word, const QString &key)
    {
        const QFontMetrics metrics(Theme::title(21));
        return 42 + metrics.horizontalAdvance(word) + 14
             + (key.isEmpty() ? 0 : 12 + Draw::keyCapWidth(Draw::shortKey(key)));
    }

protected:
    void enterEvent(QEnterEvent *event) override { m_hover.to(1); QAbstractButton::enterEvent(event); }
    void leaveEvent(QEvent *event) override { m_hover.to(0); QAbstractButton::leaveEvent(event); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Look &l = Theme::now();
        const QColor idle = Theme::mix(l.tile, l.hover, m_hover.value());
        const QColor on = Theme::mix(l.text, l.mute, m_hover.value() * 0.2);
        const qreal in = press.value();
        Draw::round(painter, QRectF(rect()).adjusted(in, in, -in, -in), 7,
                    Theme::mix(idle, on, lit.value()));
        const QColor ink = Theme::mix(l.text, l.ground, lit.value());
        Icons::paint(painter, Icon::Stop, QRectF(13, (height() - 20) / 2, 20, 20), ink);
        painter.setFont(Theme::title(21));
        painter.setPen(ink);
        painter.drawText(rect().adjusted(42, 0, -8, 0), Qt::AlignLeft | Qt::AlignVCenter, text());
        if (width() >= roomFor(text(), key)) {
            // As on the tiles: a key looks like a key wherever it is.
            if (!key.isEmpty()) {
                Draw::keyCap(painter, width() - 12, (height() - 23) / 2, Draw::shortKey(key),
                             Theme::faded(ink, 0.72));
            }
        }
        if (hasFocus()) {
            Draw::focus(painter, rect(), 7);
        }
    }

private:
    Motion m_hover{this};
};

/// What is sounding, as chips. A press on one brings it into the timeline, a
/// press on its cross stops it and leaves the others alone.
class PlayerBar::Voices : public QWidget {
public:
    explicit Voices(PlayerBar *bar) : QWidget(bar), m_bar(bar)
    {
        setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
        hide();
    }
    QList<Sounding> all;

    void refresh()
    {
        m_chips.clear();
        int x = 0;
        for (qsizetype i = 0; i < all.size(); ++i) {
            const int wide = widthOf(all.at(i));
            const bool last = i == all.size() - 1;
            if (x + wide + (last ? 0 : 46) > width()) {
                break;
            }
            m_chips.append(QRect(x, (height() - 32) / 2, wide, 32));
            x += wide + 6;
        }
        update();
    }

    /// How much room all of them would take.
    int wanted() const
    {
        int sum = 0;
        for (const Sounding &one : all) {
            sum += widthOf(one) + 6;
        }
        return std::max(0, sum - 6);
    }

protected:
    void resizeEvent(QResizeEvent *) override { refresh(); }
    void leaveEvent(QEvent *) override { m_over = -1; update(); }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        m_over = at(event->pos());
        m_overCross = m_over >= 0 && crossOf(m_chips.at(m_over)).contains(event->pos());
        update();
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        const int index = at(event->pos());
        if (index < 0 || event->button() != Qt::LeftButton) {
            return;
        }
        // By value: whoever hears of it changes the list.
        const QString path = all.at(index).path;
        if (crossOf(m_chips.at(index)).contains(event->pos())) {
            Q_EMIT m_bar->voiceStopRequested(path);
        } else {
            Q_EMIT m_bar->voiceChosen(path);
        }
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Look &l = Theme::now();
        for (int i = 0; i < m_chips.size(); ++i) {
            const QRect chip = m_chips.at(i);
            const Sounding &one = all.at(i);
            Draw::round(painter, chip, 7, i == m_over && !m_overCross ? l.hover : l.tile);
            int left = chip.left() + 12;
            if (one.copies > 1) {
                const QString copies = QStringLiteral("×%1").arg(one.copies);
                painter.setFont(Theme::title(15, 700));
                painter.setPen(one.onlyMe ? l.own : l.accent);
                painter.drawText(QRect(left, chip.top(), 60, chip.height()), Qt::AlignLeft | Qt::AlignVCenter, copies);
                left += painter.fontMetrics().horizontalAdvance(copies) + 8;
            }
            const QFont font = Theme::text(15);
            painter.setFont(font);
            painter.setPen(l.text);
            const int room = chip.right() - 28 - left;
            painter.drawText(QRect(left, chip.top(), room, chip.height()), Qt::AlignLeft | Qt::AlignVCenter,
                             QFontMetrics(font).elidedText(one.title, Qt::ElideRight, room));
            const QRect cross = crossOf(chip);
            if (i == m_over && m_overCross) {
                Draw::round(painter, cross, 6, l.hover);
            }
            Icons::paint(painter, Icon::Close, QRectF(cross.center().x() - 7, cross.center().y() - 7, 16, 16),
                         i == m_over ? l.text : l.mute);
        }
        if (m_chips.size() < all.size()) {
            painter.setFont(Theme::text(15));
            painter.setPen(l.mute);
            const int left = m_chips.isEmpty() ? 0 : m_chips.last().right() + 9;
            painter.drawText(QRect(left, 0, 44, height()), Qt::AlignLeft | Qt::AlignVCenter,
                             QStringLiteral("+%1").arg(all.size() - m_chips.size()));
        }
    }

private:
    static int widthOf(const Sounding &one)
    {
        const int copies = one.copies > 1
            ? QFontMetrics(Theme::title(15, 700)).horizontalAdvance(QStringLiteral("×%1").arg(one.copies)) + 8 : 0;
        return std::min(QFontMetrics(Theme::text(15)).horizontalAdvance(one.title), 150) + copies + 12 + 30;
    }
    static QRect crossOf(const QRect &chip) { return {chip.right() - 27, chip.top() + 3, 26, 26}; }
    int at(const QPoint &point) const
    {
        for (int i = 0; i < m_chips.size(); ++i) {
            if (m_chips.at(i).contains(point)) {
                return i;
            }
        }
        return -1;
    }

    PlayerBar   *m_bar;
    QList<QRect> m_chips;
    int          m_over = -1;
    bool         m_overCross = false;
};

PlayerBar::PlayerBar(QWidget *parent)
    : QWidget(parent)
{
    setFixedHeight(kHeight);

    m_stop = new StopButton(this);
    m_stop->setText(tr("Stop"));
    m_stop->setToolTip(tr("Stop everything (Esc)"));
    connect(m_stop, &QAbstractButton::clicked, this, &PlayerBar::stopRequested);

    m_play = new Button(Icon::Play, tr("Play (Space)"), this, Button::Kind::Tile);
    m_play->setHeight(kButton);
    connect(m_play, &QAbstractButton::clicked, this, &PlayerBar::playPauseRequested);

    m_loop = new Button(Icon::Loop, tr("Repeat the sound over and over"), this, Button::Kind::Tile);
    m_loop->setHeight(kButton);
    m_loop->setCheckable(true);
    connect(m_loop, &QAbstractButton::toggled, this, &PlayerBar::loopToggled);

    m_gain = new Slider(0, 200, 100, tr("The volume of this sound"), this);
    connect(m_gain, &QAbstractSlider::valueChanged, this, [this](int percent) {
        m_shown.gainPercent = percent;
        update();
        Q_EMIT gainChanged(percent);
    });

    m_boost = new Button(QStringLiteral("×6"), this, Button::Kind::Tile);
    m_boost->setCheckable(true);
    m_boost->setToolTip(tr("Everything six times louder: the sounds and the programs on the air"));
    m_boost->setIcon(Icon::Nuke);
    connect(m_boost, &QAbstractButton::toggled, this, &PlayerBar::boostToggled);

    m_menu = new Button(Icon::Dots, tr("Key, name, category and the rest"), this);
    m_menu->setHeight(kButton);
    connect(m_menu, &QAbstractButton::clicked, this, [this] {
        Q_EMIT menuRequested(m_menu->mapToGlobal(QPoint(m_menu->width(), 0))); // its upper right corner
    });

    m_add = new Button(tr("Add"), this, Button::Kind::Solid);
    m_add->setIcon(Icon::Plus);
    m_add->setHeight(kButton);
    m_add->hide();
    connect(m_add, &QAbstractButton::clicked, this, &PlayerBar::addRequested);

    m_voices = new Voices(this);
    m_lamps = new Equalizer(Equalizer::Kind::Strip, this);

    m_edit = new QLineEdit(this);
    m_edit->hide();
    m_edit->installEventFilter(this);
    m_edit->setAccessibleName(tr("The name of the sound"));
}

// ---------------------------------------------------------------------------

QString PlayerBar::timeText() const
{
    if (m_shown.source == Source::Nothing) {
        return {};
    }
    QString text = formatDuration(std::max<qint64>(m_shown.durationMs, 500));
    if (m_shown.durationMs <= 0) {
        text.clear();
    }
    if (m_shown.positionMs >= 0) {
        text = formatPosition(m_shown.positionMs) + QStringLiteral(" / ") + text;
        if (m_shown.onlyMe) {
            text += tr(", only you can hear it");
        }
    }
    return text;
}

void PlayerBar::present(const Shown &shown)
{
    const Shown before = m_shown;
    m_shown = shown;

    if (before.source != shown.source || before.adding != shown.adding) {
        endRename(false);
        refreshAdd();
    } else if (before.name != shown.name && m_edit->isVisible()) {
        endRename(false);
    }
    m_live.to(shown.positionMs >= 0 ? 1 : 0);
    m_play->setIcon(shown.positionMs >= 0 && !shown.paused ? Icon::Pause : Icon::Play);
    m_play->setEnabled(shown.source != Source::Nothing);
    if (before.gainPercent != shown.gainPercent || before.source != shown.source) {
        const QSignalBlocker blocker(m_gain);
        m_gain->setValue(shown.gainPercent);
        m_gain->update();
        update();
    }

    const QString time = timeText();
    if (before.name != shown.name || time != m_time) {
        m_time = time;
        update(nameRect().adjusted(-8, -4, 8, 26));
    }
}

void PlayerBar::setSounding(const QList<Sounding> &all)
{
    m_stop->lit.to(all.isEmpty() ? 0 : 1);
    if (m_voices->all != all) {
        m_voices->all = all;
        m_voices->refresh();
        arrange();
    }
}

void PlayerBar::setPanelShown(bool on)
{
    if (m_panelShown != on) {
        m_panelShown = on;
        arrange();
    }
}

void PlayerBar::setLoop(bool on)
{
    const QSignalBlocker blocker(m_loop);
    if (m_loop->isChecked() != on) {
        m_loop->setChecked(on);
    }
}

void PlayerBar::setBoost(bool on)
{
    if (m_boost->isChecked() != on) {
        m_boost->setChecked(on);
    }
}

void PlayerBar::setStopKey(const QString &key)
{
    m_stop->key = key;
    m_stop->setAccessibleDescription(key);
    m_stop->update();
    arrange();
}

void PlayerBar::setAddText(const QString &text)
{
    m_addText = text;
    refreshAdd();
}

/// The button stays where it is once the sound has been added, and says so:
/// gone from under the mouse, it would leave one wondering whether it worked.
void PlayerBar::refreshAdd()
{
    m_add->setEnabled(m_shown.adding == Shown::Adding::Can);
    m_add->setText(m_shown.adding == Shown::Adding::Done ? tr("You have it already")
                   : m_shown.adding == Shown::Adding::Coming ? tr("Downloading…") : m_addText);
    arrange();
}

// ---------------------------------------------------------------------------

void PlayerBar::resizeEvent(QResizeEvent *) { arrange(); }

void PlayerBar::arrange()
{
    const int top = 9;
    const bool narrow = width() < 640;
    // A combination may be too long for a narrow window; there the word stays
    // and the key goes.
    const int wanted = std::max(narrow ? 112 : 128, StopButton::roomFor(m_stop->text(), m_stop->key));
    m_stop->setGeometry(16, top, std::min(wanted, narrow ? 136 : 200), kButton);
    int x = m_stop->geometry().right() + 9;
    m_play->move(x, top);
    x += kButton + 8;
    m_loop->move(x, top);

    const bool library = m_shown.source == Source::Library;
    const bool catalog = m_shown.source == Source::Catalog;
    // The overdrive keeps its place for whatever is playing: it must not jump
    // under the hand that is reaching for it.
    int right = width() - 10;
    m_menu->setVisible(library && !m_panelShown);
    m_menu->move(right - kButton, top);
    right -= m_panelShown ? 6 : kButton + 2;
    m_boost->setVisible(!catalog && !narrow);
    const int boost = 76;
    m_boost->setGeometry(right - boost, top, boost, kButton);
    m_boost->setHeight(kButton);
    if (m_boost->isVisibleTo(this)) {
        right -= boost + 12;
    }
    m_gain->setVisible(library && !narrow && !m_panelShown);
    m_gainLeft = 0;
    if (m_gain->isVisibleTo(this)) {
        const int room = 196;
        m_gainLeft = right - room;
        m_gain->setGeometry(m_gainLeft, 30, room - 48, 26);
        right = m_gainLeft - 18;
    }
    m_add->setVisible(catalog);
    if (catalog) {
        const int wide = std::min(m_add->sizeHint().width(), width() - 420);
        m_add->setGeometry(width() - 16 - wide, top, wide, kButton);
        right = m_add->x() - 14;
    }
    // Only a wide window has a middle: there the sound is to be seen, and as soon
    // as there are several, which they are. In a window as wide as the screen
    // most of the bar used to be empty.
    const int left = m_loop->geometry().right() + 15;
    const int copies = m_voices->all.isEmpty() ? 0 : m_voices->all.first().copies;
    const bool several = m_voices->all.size() > 1 || copies > 1;
    const bool roomy = right - left > 620;
    int lamps = 0;
    if (roomy) {
        const int name = std::clamp((right - left) / 3, 240, 360);
        const int from = left + name + 16;
        const int middle = right - 8 - from;
        lamps = middle;
        if (several) {
            const int chips = std::min(m_voices->wanted(), middle * 3 / 5);
            lamps = middle - chips - 14;
            if (lamps < 180) {
                lamps = 0;
            }
            m_voices->setGeometry(from, top, lamps ? chips : middle, kButton);
        }
        m_lamps->setGeometry(from + middle - lamps, top, lamps, kButton);
        right = left + name;
    }
    m_voices->setVisible(roomy && several);
    m_lamps->setVisible(lamps > 0);
    m_nameRight = right;
    if (m_edit->isVisible()) {
        m_edit->setGeometry(nameRect().adjusted(-10, 2, 0, 8));
    }
    update();
}

QRect PlayerBar::nameRect() const
{
    const int left = m_loop->geometry().right() + 15;
    return QRect(left, 9, std::max(0, m_nameRight - left), 26);
}

void PlayerBar::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const Look &l = Theme::now();
    painter.fillRect(rect(), l.side);

    const QRect name = nameRect();
    if (!m_edit->isVisible()) {
        // A long name is set a little smaller before it is cut: the end of it
        // is often the only part that tells two sounds apart.
        int size = 20;
        while (size > 17 && QFontMetrics(Theme::title(size)).horizontalAdvance(m_shown.name) > name.width()) {
            --size;
        }
        const QFont font = Theme::title(size);
        painter.setFont(font);
        painter.setPen(m_shown.source == Source::Nothing
                           ? l.mute : Theme::mix(l.mute, l.text, 0.35 + 0.65 * m_live.value()));
        const QString text = m_shown.source == Source::Nothing
            ? tr("Press a sound to see it here, press it twice to play it") : m_shown.name;
        if (m_shown.source == Source::Nothing) {
            // In two lines if it has to be.
            painter.setFont(Theme::text(16));
            painter.drawText(name.adjusted(0, 0, 0, 20), int(Qt::AlignLeft | Qt::AlignVCenter) | Qt::TextWordWrap, text);
        } else {
            painter.drawText(name, Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine,
                             QFontMetrics(font).elidedText(text, Qt::ElideRight, name.width()));
        }
        QFont small = Theme::text(14);
        // Digits of one width: the text must not tremble as the time goes.
        small.setFeature("tnum", 1);
        painter.setFont(small);
        painter.setPen(l.mute);
        painter.drawText(QRect(name.left(), 36, name.width(), 19), Qt::AlignLeft | Qt::AlignVCenter,
                         QFontMetrics(small).elidedText(m_time, Qt::ElideRight, name.width()));
    }

    if (m_gainLeft > 0) {
        // Named, like the overall one in the sidebar. With a loudspeaker for a
        // caption nobody could tell which of the two was which.
        painter.setFont(Theme::text(14));
        painter.setPen(l.mute);
        painter.drawText(QRect(m_gainLeft, 10, 190, 19), Qt::AlignLeft | Qt::AlignVCenter,
                         tr("Volume of this sound"));
        QFont small = Theme::text(15);
        small.setFeature("tnum", 1);
        painter.setFont(small);
        painter.setPen(l.text);
        painter.drawText(QRect(m_gain->geometry().right() + 1, 30, 48, 26),
                         Qt::AlignRight | Qt::AlignVCenter,
                         QStringLiteral("%1 %").arg(m_shown.gainPercent));
    }
}

// ---------------------------------------------------------------------------
// Renaming in place
// ---------------------------------------------------------------------------

void PlayerBar::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (m_shown.source == Source::Library && nameRect().adjusted(0, 0, 0, 20).contains(event->pos())) {
        beginRename();
    }
}

void PlayerBar::beginRename()
{
    if (m_shown.source != Source::Library) {
        return;
    }
    m_edit->setText(m_shown.name);
    m_edit->show();
    arrange();
    m_edit->setFocus();
    m_edit->selectAll();
}

void PlayerBar::endRename(bool keep)
{
    if (!m_edit->isVisible()) {
        return;
    }
    const QString name = m_edit->text().trimmed();
    m_edit->hide();
    update();
    window()->setFocus();
    if (keep && !name.isEmpty() && name != m_shown.name) {
        Q_EMIT renamed(name);
    }
}

bool PlayerBar::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_edit) {
        if (event->type() == QEvent::KeyPress) {
            const int key = static_cast<QKeyEvent *>(event)->key();
            if (key == Qt::Key_Return || key == Qt::Key_Enter) {
                endRename(true);
                return true;
            }
            if (key == Qt::Key_Escape) {
                endRename(false);
                return true;
            }
        } else if (event->type() == QEvent::FocusOut) {
            // Clicking elsewhere keeps what has been typed: throwing it away
            // because of where the mouse went would be a trap.
            endRename(true);
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace sp
