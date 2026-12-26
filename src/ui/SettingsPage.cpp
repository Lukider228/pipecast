#include "ui/SettingsPage.h"

#include "audio/VirtualMic.h"
#include "core/Autostart.h"
#include "core/Settings.h"
#include "input/HotkeyClient.h"
#include "input/KeyNames.h"
#include "net/UpdateChecker.h"
#include "net/Updater.h"
#include "ui/ColourPicker.h"
#include "ui/Controls.h"
#include "ui/PageStack.h"
#include "ui/SoundTile.h"
#include "ui/Theme.h"
#include "ui/VoiceWay.h"

#include <QBoxLayout>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QFileDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPropertyAnimation>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <memory>

namespace sp {
namespace {

struct Gesture { const char *keys; const char *what; };
/// Keys as they are written on the keyboard, several to a line.
const Gesture kGestures[] = {
    {QT_TRANSLATE_NOOP("sp::SettingsPage", "Space"), QT_TRANSLATE_NOOP("sp::SettingsPage", "play and pause")},
    {"Esc",      QT_TRANSLATE_NOOP("sp::SettingsPage", "stop everything")},
    {"↑ ↓ ← →",  QT_TRANSLATE_NOOP("sp::SettingsPage", "go from sound to sound")},
    {"Enter",    QT_TRANSLATE_NOOP("sp::SettingsPage", "play the selected one")},
    {"F2",       QT_TRANSLATE_NOOP("sp::SettingsPage", "rename it")},
    {"Del",      QT_TRANSLATE_NOOP("sp::SettingsPage", "move it to the trash")},
    {QT_TRANSLATE_NOOP("sp::SettingsPage", "A…Z"), QT_TRANSLATE_NOOP("sp::SettingsPage", "just type to search")},
    {QT_TRANSLATE_NOOP("sp::SettingsPage", "Ctrl wheel"),
     QT_TRANSLATE_NOOP("sp::SettingsPage", "volume of the sound under the mouse")},
};

struct Action { const char *id; const char *name; };
const Action kActions[] = {
    {"stop-all",     QT_TRANSLATE_NOOP("sp::SettingsPage", "Stop everything")},
    {"pause-resume", QT_TRANSLATE_NOOP("sp::SettingsPage", "Pause and resume")},
};

QLabel *words(const QString &text, QWidget *parent, bool mute = false, int px = 16)
{
    auto *label = new QLabel(text, parent);
    label->setFont(Theme::text(px));
    label->setWordWrap(true);
    if (mute) {
        label->setForegroundRole(QPalette::PlaceholderText);
    }
    label->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    return label;
}

/// A theme: its ground with its tiles on it, one of them playing.
class ThemeSwatch : public QAbstractButton {
public:
    ThemeSwatch(const Look &look, QWidget *parent) : QAbstractButton(parent), look(look)
    {
        setCheckable(true);
        setAutoExclusive(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setText(QCoreApplication::translate("Theme", look.name));
        setAccessibleName(text());
        // At once: the wave that spreads from here is the animation, and it shows
        // the window as it was at its very beginning.
        connect(this, &QAbstractButton::toggled, this, [this](bool on) { m_on.jump(on ? 1 : 0); });
    }
    QSize sizeHint() const override { return {64, 86}; }
    const Look &look;

protected:
    void enterEvent(QEnterEvent *event) override { m_hover.to(1); QAbstractButton::enterEvent(event); }
    void leaveEvent(QEvent *event) override { m_hover.to(0); QAbstractButton::leaveEvent(event); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Look &l = Theme::now();
        const QRectF whole(0, 0, 64, 64);
        const QRectF card = whole.adjusted(4, 4, -4, -4);
        QPainterPath shape;
        shape.addRoundedRect(card, 11, 11);
        painter.save();
        painter.setClipPath(shape);
        painter.fillRect(card, look.ground);
        painter.fillRect(QRectF(card.left(), card.top(), 15, card.height()), look.side);
        for (int i = 0; i < 4; ++i) {
            const QRectF tile(card.left() + 21 + i % 2 * 15, card.top() + 13 + i / 2 * 16, 12, 13);
            Draw::round(painter, tile, 3, i == 1 ? Theme::accentFill(look, tile) : QBrush(look.tile));
        }
        painter.restore();
        // On its own ground a card would have no edge at all.
        Draw::outline(painter, card, 11, Theme::faded(l.mute, 0.45 * (1 - m_on.value())), 1);
        const qreal ring = std::max(m_on.value(), m_hover.value() * 0.5);
        if (ring > 0) {
            Draw::outline(painter, whole, 14, Theme::faded(l.text, ring), 2);
        }
        if (m_on.value() > 0) {
            const QRectF badge(44, 0, 20, 20);
            painter.setOpacity(m_on.value());
            painter.setPen(QPen(l.ground, 2));
            painter.setBrush(Theme::accentFill(badge));
            painter.drawEllipse(badge.adjusted(1, 1, -1, -1));
            Icons::paint(painter, Icon::Check, QRectF(badge.left() + 3, badge.top() + 3, 14, 14), l.ink);
            painter.setOpacity(1);
        }
        const QFont font = Theme::text(14, isChecked() ? 600 : 400);
        painter.setFont(font);
        painter.setPen(Theme::mix(l.mute, l.text, std::max(m_on.value(), m_hover.value())));
        painter.drawText(QRect(-4, 66, width() + 8, 20), Qt::AlignCenter,
                         QFontMetrics(font).elidedText(text(), Qt::ElideRight, width() + 6));
        if (hasFocus()) {
            Draw::focus(painter, whole, 14);
        }
    }

private:
    Motion m_on{this, 160};
    Motion m_hover{this};
};

/// The mark of the program as large as it can be judged by.
class MarkPreview : public QWidget {
public:
    using QWidget::QWidget;
    QSize sizeHint() const override { return {52, 52}; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        Icons::logo(painter, QRectF(0, 0, 52, 52));
    }
};

/// The way out, in the corner, with the key that does the same written under
/// it.
class CloseButton : public QAbstractButton {
public:
    explicit CloseButton(QWidget *parent) : QAbstractButton(parent)
    {
        setToolTip(QCoreApplication::translate("sp::SettingsPage", "Close the settings (Esc)"));
        setAccessibleName(toolTip());
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        resize(40, 60);
    }

protected:
    void enterEvent(QEnterEvent *event) override { m_hover.to(1); QAbstractButton::enterEvent(event); }
    void leaveEvent(QEvent *event) override { m_hover.to(0); QAbstractButton::leaveEvent(event); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Look &l = Theme::now();
        const QColor ink = Theme::mix(l.mute, l.text, std::max(m_hover.value(), hasFocus() ? 1.0 : 0.0));
        painter.setPen(QPen(ink, 2));
        painter.setBrush(Theme::faded(l.tile, m_hover.value()));
        painter.drawEllipse(QRectF(3, 1, 34, 34));
        Icons::paint(painter, Icon::Close, QRectF(11, 9, 18, 18), ink);
        if (height() > 50) {
            painter.setFont(Theme::text(13, 600));
            painter.setPen(ink);
            painter.drawText(QRect(0, 38, 40, 18), Qt::AlignCenter, QStringLiteral("Esc"));
        }
    }

private:
    Motion m_hover{this};
};

/// The keys of the window as they look on a keyboard, two columns of them.
class CheatSheet : public QWidget {
public:
    explicit CheatSheet(QWidget *parent) : QWidget(parent)
    {
        setMinimumHeight(kLine * 4);
    }

protected:
    void resizeEvent(QResizeEvent *) override
    {
        setFixedHeight(kLine * (columns() == 2 ? 4 : 8));
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Look &l = Theme::now();
        const int lines = columns() == 2 ? 4 : 8;
        const int wide = width() / columns();
        int index = 0;
        for (const Gesture &gesture : kGestures) {
            const int left = index / lines * wide;
            const int top = index % lines * kLine;
            int x = left;
            for (const QString &key : SettingsPage::tr(gesture.keys).split(QLatin1Char(' '))) {
                const int cap = Draw::keyCapWidth(key);
                Draw::keyCap(painter, x + cap, top + 4, key, l.text);
                x += cap + 4;
            }
            const QFont font = Theme::text(15);
            painter.setFont(font);
            painter.setPen(l.mute);
            const int from = left + 130; // past four arrows in a row
            painter.drawText(QRect(from, top, left + wide - from - 10, kLine - 1), Qt::AlignLeft | Qt::AlignVCenter,
                             QFontMetrics(font).elidedText(SettingsPage::tr(gesture.what), Qt::ElideRight,
                                                           left + wide - from - 10));
            ++index;
        }
    }

private:
    static constexpr int kLine = 32;
    int columns() const { return width() < 560 ? 1 : 2; }
};

QString keyText(const QString &combo)
{
    int code = 0;
    int mods = 0;
    return !combo.isEmpty() && parseCombo(combo, &code, &mods) ? comboName(code, mods) : QString();
}

/// A heading inside a page.
QLabel *heading(const QString &text, QWidget *parent)
{
    auto *label = words(text, parent, true, 14);
    label->setContentsMargins(0, 20, 0, 4);
    return label;
}

} // namespace

/// One line of a page: what it is, a word about it underneath, the control at
/// the right edge.
class SettingRow : public QWidget {
public:
    SettingRow(const QString &title, const QString &note, const QList<QWidget *> &controls,
               QWidget *parent, int least = 62)
        : QWidget(parent)
    {
        setMinimumHeight(least);
        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(0, 9, 0, 10);
        layout->setSpacing(8);
        auto *text = new QVBoxLayout;
        text->setSpacing(1);
        text->addStretch(1);
        m_title = words(title, this);
        text->addWidget(m_title);
        m_note = words(note, this, true, 14);
        m_note->setVisible(!note.isEmpty());
        text->addWidget(m_note);
        text->addStretch(1);
        layout->addLayout(text, 1);
        layout->addSpacing(8);
        for (QWidget *control : controls) {
            control->setParent(this);
            layout->addWidget(control);
        }
    }
    void setTitle(const QString &text) { m_title->setText(text); }
    void setNote(const QString &text)
    {
        m_note->setText(text);
        m_note->setVisible(!text.isEmpty());
    }
    QString note() const { return m_note->text(); }
    QLabel *noteLabel() const { return m_note; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter(this).fillRect(QRect(0, height() - 1, width(), 1), Theme::now().line);
    }

private:
    QLabel *m_title;
    QLabel *m_note;
};

namespace {

/// A page that scrolls if it has to.
QWidget *sheetOf(const QList<QWidget *> &lines)
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *body = new QWidget(scroll);
    scroll->setWidget(body);
    auto *layout = new QVBoxLayout(body);
    layout->setContentsMargins(16, 0, 16, 18);
    layout->setSpacing(0);
    for (QWidget *line : lines) {
        layout->addWidget(line);
    }
    layout->addStretch(1);
    return scroll;
}

} // namespace

// ---------------------------------------------------------------------------

/// What the theme and the accent do to the sounds, before anything has been
/// closed. It says at the same time what the colours mean.
class LookPreview : public QWidget {
public:
    explicit LookPreview(QWidget *parent = nullptr) : QWidget(parent)
    {
        const struct { QString title; QString key; SoundTile::Playing playing; } samples[] = {
            {SettingsPage::tr("Silent"), QStringLiteral("3"), SoundTile::Playing::No},
            {SettingsPage::tr("Everybody hears it"), QString(), SoundTile::Playing::ForAll},
            {SettingsPage::tr("Only you hear it"), QString(), SoundTile::Playing::ForMe}};
        int index = 0;
        for (const auto &sample : samples) {
            auto *tile = new SoundTile(this);
            tile->setAttribute(Qt::WA_TransparentForMouseEvents);
            tile->setItem({QString::number(index), sample.title, 4000 + index * 3000, sample.key, {}, index});
            auto wave = std::make_shared<WaveThumb>();
            for (int bin = 0; bin < WaveThumb::kBins; ++bin) {
                const double t = double(bin) / WaveThumb::kBins;
                wave->level[size_t(bin)] = uint8_t(235 * std::abs(std::sin(t * (17 + index * 6)) * std::sin(t * 5.1 + index))
                                                   * (0.55 + 0.45 * std::abs(std::sin(bin * 1.7))) + 6);
            }
            wave->durationMs = 4000 + index * 3000;
            tile->setWave(wave);
            tile->setPlaying(sample.playing, 0.45);
            m_tiles.append(tile);
            ++index;
        }
        // As high as the higher of the two ways of showing them: everything below
        // used to jump at every change from tiles to rows.
        setFixedHeight(kTall);
        connect(Theme::notifier(), &Theme::Notifier::changed, this, [this] {
            for (SoundTile *tile : std::as_const(m_tiles)) {
                tile->refreshWave();
            }
        });
    }
    void setRows(bool rows)
    {
        if (m_rows == rows) {
            return;
        }
        // One picture into the other. The three used to travel to their new
        // places, all at once and right through each other.
        auto *old = new Dissolve(this);
        m_rows = rows;
        for (int i = 0; i < m_tiles.size(); ++i) {
            m_tiles.at(i)->setRow(rows);
            m_tiles.at(i)->setGeometry(placeOf(i));
        }
        old->start(220);
    }

protected:
    void resizeEvent(QResizeEvent *) override
    {
        for (int i = 0; i < m_tiles.size(); ++i) {
            m_tiles.at(i)->setGeometry(placeOf(i));
        }
    }

private:
    static constexpr int kTall = SoundTile::kRowHeight * 3 + 8;

    QRect placeOf(int index) const
    {
        if (m_rows) {
            return {0, index * (SoundTile::kRowHeight + 4), width(), SoundTile::kRowHeight};
        }
        const int wide = (width() - 20) / 3;
        return {index * (wide + 10), (kTall - SoundTile::kTileHeight) / 2, wide, SoundTile::kTileHeight};
    }
    QList<SoundTile *> m_tiles;
    bool m_rows = false;
};

namespace {

constexpr int kNavWide = 206;
constexpr int kColumn = 720;
constexpr int kGap = 32;
constexpr int kCorner = 72; ///< for the cross
constexpr int kNarrow = 640;

/// A line that needs the whole width: the name above, the choice under it.
QWidget *block(const QString &title, const QString &note, QWidget *body, QWidget *before = nullptr)
{
    auto *line = new QWidget;
    auto *layout = new QHBoxLayout(line);
    layout->setContentsMargins(0, 16, 0, 6);
    layout->setSpacing(16);
    if (before) {
        before->setFixedSize(before->sizeHint());
        layout->addWidget(before, 0, Qt::AlignTop);
    }
    auto *column = new QVBoxLayout;
    column->setSpacing(1);
    column->addWidget(words(title, line));
    if (!note.isEmpty()) {
        column->addWidget(words(note, line, true, 14));
    }
    column->addSpacing(8);
    column->addWidget(body);
    layout->addLayout(column, 1);
    return line;
}

} // namespace

SettingsPage::SettingsPage(Settings *settings, VirtualMic *mic, HotkeyClient *hotkeys, QWidget *parent)
    : QWidget(parent)
    , m_settings(settings)
    , m_mic(mic)
    , m_hotkeys(hotkeys)
{
    m_nav = new QWidget(this);
    m_navLayout = new QVBoxLayout(m_nav);
    m_navLayout->setContentsMargins(10, 14, 10, 8);
    m_navLayout->setSpacing(2);
    auto *title = words(tr("Settings"), m_nav);
    title->setFont(Theme::title(23, 700));
    title->setContentsMargins(10, 0, 0, 0);
    m_navLayout->addWidget(title);
    m_sectionChoice = new Choice(tr("Section of the settings"), this);

    const auto group = [this](const QString &name) {
        auto *label = words(name, m_nav, true, 14);
        label->setContentsMargins(10, 14, 0, 4);
        m_navLayout->addWidget(label);
    };
    const auto section = [this](Icon icon, const QString &name) {
        auto *button = new NavButton(icon, name, m_nav);
        const int index = int(m_sections.size());
        connect(button, &QAbstractButton::clicked, this, [this, index] { openSection(index); });
        m_navLayout->addWidget(button);
        m_sections.append(button);
        m_sectionChoice->addItem(name);
    };
    group(tr("Sound"));
    section(Icon::Note, tr("Sounds"));
    section(Icon::Mic, tr("Microphone"));
    section(Icon::Key, tr("Keys"));
    group(tr("Application"));
    section(Icon::Palette, tr("Look"));
    section(Icon::Gear, tr("Program"));
    m_navLayout->addStretch(1);
    connect(m_sectionChoice, &QComboBox::activated, this, &SettingsPage::openSection);

    m_title = new Label(QString(), this);
    m_title->setFont(Theme::title(25));
    auto *close = new CloseButton(this);
    connect(close, &QAbstractButton::clicked, this, &SettingsPage::closeRequested);
    m_close = close;

    m_pages = new PageStack(this);
    m_sheets = {soundsPage(), microphonePage(), keysPage(), lookPage(), programPage()};
    for (QWidget *page : std::as_const(m_sheets)) {
        m_pages->addPage(page);
    }
    openSection(Sounds);

    connect(m_mic, &VirtualMic::statusChanged, this, &SettingsPage::refreshMicrophone);
    connect(m_settings, &Settings::hotkeysChanged, this, &SettingsPage::refreshKeys);
    if (m_hotkeys) {
        connect(m_hotkeys, &HotkeyClient::connected, this, &SettingsPage::refreshKeys);
        connect(m_hotkeys, &HotkeyClient::disconnected, this, &SettingsPage::refreshKeys);
    }
    refreshMicrophone();
    refreshKeys();
}

void SettingsPage::refresh()
{
    m_folder->setNote(m_settings->soundFolder());
    m_mode->setCurrent(m_settings->singleSoundMode() ? 0 : 1);
    m_autostart->setChecked(Autostart::isOn()); // the system settings switch it too
    refreshSources();
    refreshMicrophone();
    refreshKeys();
}

void SettingsPage::openSection(int index)
{
    for (int i = 0; i < m_sections.size(); ++i) {
        m_sections.at(i)->setLit(i == index);
    }
    m_sectionChoice->setCurrentIndex(index);
    m_title->setText(m_sections.at(index)->text());
    m_pages->show(m_sheets.at(index));
}

void SettingsPage::setFoot(QWidget *foot)
{
    if (m_foot) {
        m_foot->removeEventFilter(this);
    }
    m_foot = foot;
    if (foot) {
        foot->setParent(this);
        foot->installEventFilter(this); // it grows when it is divided in two
        foot->show();
    }
    arrange();
}

bool SettingsPage::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_foot && event->type() == QEvent::Resize && m_edge == 0) {
        arrange();
    }
    return QWidget::eventFilter(watched, event);
}

void SettingsPage::resizeEvent(QResizeEvent *) { arrange(); }

/// The column of the sections is as wide as it is, the contents no wider than
/// can be read, and what is left in a large window goes to both sides evenly.
void SettingsPage::arrange()
{
    const bool narrow = width() < kNarrow;
    m_nav->setVisible(!narrow);
    m_title->setVisible(!narrow);
    m_sectionChoice->setVisible(narrow);
    m_progress->setFixedWidth(narrow ? 56 : 170); // the words beside it need the room more
    if (narrow) {
        m_edge = 0;
        m_sectionChoice->setGeometry(16, 12, width() - 32 - 48, 38);
        m_close->setGeometry(width() - 52, 13, 40, 36); // without the word: it is under it that the page begins
        int bottom = height();
        if (m_foot) {
            m_navLayout->removeWidget(m_foot);
            m_foot->setParent(this);
            m_foot->setGeometry(8, height() - m_foot->height() - 8, width() - 16, m_foot->height());
            m_foot->show();
            bottom = m_foot->y() - 8;
        }
        m_pages->setGeometry(0, 62, width(), std::max(0, bottom - 62));
    } else {
        if (m_foot && m_foot->parentWidget() != m_nav) {
            m_foot->setParent(m_nav);
            m_navLayout->addWidget(m_foot);
            m_foot->show();
        }
        const int left = std::max(0, (width() - kNavWide - kGap - kColumn - kCorner) / 2);
        m_edge = left + kNavWide;
        m_nav->setGeometry(left, 0, kNavWide, height());
        const int x = m_edge + kGap;
        const int column = std::min(kColumn, width() - x - kCorner);
        m_title->setGeometry(x, 18, column, 34);
        m_close->setGeometry(x + column + 18, 18, 40, 60);
        m_pages->setGeometry(x - 16, 62, column + 32, height() - 62); // the sheets have margins of their own
    }
    update();
}

void SettingsPage::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    const Look &l = Theme::now();
    painter.fillRect(rect(), l.ground);
    if (m_edge > 0) {
        painter.fillRect(QRect(0, 0, m_edge, height()), l.side);
        painter.fillRect(QRect(m_edge - 1, 0, 1, height()), l.line);
    }
}

// ---------------------------------------------------------------------------
// The pages
// ---------------------------------------------------------------------------

QWidget *SettingsPage::soundsPage()
{
    auto *open = new Button(tr("Open"));
    open->setHeight(38);
    connect(open, &QAbstractButton::clicked, this, &SettingsPage::openFolderRequested);
    auto *change = new Button(tr("Change…"));
    change->setHeight(38);
    connect(change, &QAbstractButton::clicked, this, [this] {
        const QString dir = QFileDialog::getExistingDirectory(this, tr("The sounds folder"),
                                                              m_settings->soundFolder());
        if (!dir.isEmpty() && dir != m_settings->soundFolder()) {
            m_settings->setSoundFolder(dir);
            m_folder->setNote(dir);
            Q_EMIT folderChanged(dir);
        }
    });
    m_folder = new SettingRow(tr("Sounds folder"), m_settings->soundFolder(), {open, change}, this);
    m_folder->noteLabel()->setTextInteractionFlags(Qt::TextSelectableByMouse);

    // A choice between two ways of working, not something that is on or off:
    // with a switch the second one would have had no name.
    m_mode = new Segmented({tr("One sound at a time"), tr("Overlap")});
    m_mode->setAccessibleName(tr("When another sound is started"));
    connect(m_mode, &Segmented::chosen, this,
            [this](int index) { m_settings->setSingleSoundMode(index == 0); });

    auto *level = new Switch(tr("Even out the volume of new sounds"));
    level->setChecked(m_settings->levelNewSounds());
    connect(level, &QAbstractButton::toggled, this,
            [this](bool on) { m_settings->setLevelNewSounds(on); });

    return sheetOf({m_folder,
                    new SettingRow(tr("When another sound is started"), {}, {m_mode}, this),
                    new SettingRow(tr("Even out the volume of new sounds"),
                                   tr("One that is added gets the volume its neighbours have. The old ones stay as they are"),
                                   {level}, this)});
}

QWidget *SettingsPage::microphonePage()
{
    m_way = new VoiceWay(this);
    auto *way = new QWidget(this);
    auto *around = new QVBoxLayout(way);
    around->setContentsMargins(0, 8, 0, 8);
    around->addWidget(m_way);

    auto *repair = new Button(tr("Repair"), nullptr, Button::Kind::Solid);
    connect(repair, &QAbstractButton::clicked, this, &SettingsPage::repair);
    m_broken = new SettingRow({}, {}, {repair}, this);

    m_source = new Choice(tr("The voice is taken from"));
    m_source->setMaximumWidth(340);
    connect(m_source, &QComboBox::activated, this, [this] {
        const bool other = m_source->currentData().toString() != VirtualMic::configuredSource();
        m_confirm->setVisible(other);
    });
    m_sourceRow = new SettingRow(tr("The voice is taken from"), {}, {m_source}, this);

    auto *yes = new Button(tr("Switch over"), nullptr, Button::Kind::Solid);
    connect(yes, &QAbstractButton::clicked, this, &SettingsPage::changeSource);
    auto *no = new Button(tr("Leave it"));
    connect(no, &QAbstractButton::clicked, this, [this] {
        m_confirm->hide();
        refreshSources();
    });
    m_confirm = new SettingRow(tr("Switch to this microphone?"),
                               tr("You will not be heard for a second"), {yes, no}, this);
    m_confirm->hide();
    return sheetOf({way, m_broken, m_sourceRow, m_confirm});
}

QWidget *SettingsPage::keysPage()
{
    m_service = new SettingRow({}, {}, {}, this);
    m_service->noteLabel()->setTextInteractionFlags(Qt::TextSelectableByMouse);

    m_keyArea = new QWidget(this);
    auto *area = new QVBoxLayout(m_keyArea);
    area->setContentsMargins(0, 0, 0, 0);
    area->setSpacing(0);
    for (const Action &action : kActions) {
        const QString id = QString::fromLatin1(action.id);
        auto *key = new KeyButton;
        connect(key, &QAbstractButton::clicked, this,
                [this, id, name = tr(action.name)] { Q_EMIT keyRequested(id, name); });
        auto *clear = new Button(Icon::Close, tr("Take the key away"));
        clear->setHeight(34);
        // Its place is kept while it is hidden: the key must not move away
        // from under the mouse that has just set it.
        QSizePolicy keep = clear->sizePolicy();
        keep.setRetainSizeWhenHidden(true);
        clear->setSizePolicy(keep);
        connect(clear, &QAbstractButton::clicked, this, [this, id] { m_settings->bindKey(id, {}); });
        m_actionKeys.insert(id, key);
        m_actionClear.insert(id, clear);
        area->addWidget(new SettingRow(tr(action.name), {}, {key, clear}, m_keyArea, 50));
    }

    // At the /dev/input level Num Lock does not change the code of a key: "0
    // or Insert" is decided a layer above. Without this switch the numpad
    // would fire sounds in games that are steered with it.
    m_numLock = new Switch(tr("Numeric keypad only with Num Lock on"));
    m_numLock->setChecked(m_settings->numpadNeedsNumLock());
    connect(m_numLock, &QAbstractButton::toggled, this, [this](bool on) {
        m_settings->setNumpadNeedsNumLock(on);
        if (m_hotkeys) {
            m_hotkeys->setNumpadNeedsNumLock(on);
        }
    });
    area->addWidget(new SettingRow(tr("Numeric keypad only with Num Lock on"),
        tr("If you steer with the numpad in games. If the keys fall silent, press Num Lock twice"),
        {m_numLock}, m_keyArea));

    area->addWidget(heading(tr("Keys of the sounds"), m_keyArea));
    m_noSoundKeys = words(tr("None yet. Press a sound with the right button and choose \"Give it a key\""),
                          m_keyArea, true, 15);
    area->addWidget(m_noSoundKeys);
    auto *holder = new QWidget(m_keyArea);
    m_soundKeys = new QVBoxLayout(holder);
    m_soundKeys->setContentsMargins(0, 0, 0, 0);
    m_soundKeys->setSpacing(0);
    area->addWidget(holder);

    return sheetOf({m_service, m_keyArea, heading(tr("Only in this window"), this), new CheatSheet(this)});
}

QWidget *SettingsPage::lookPage()
{
    m_preview = new LookPreview;
    m_preview->setRows(m_settings->soundView() == QLatin1String("rows"));

    // Two lines of one length. Left to the width of the window, the last of the
    // dark ones used to stand in a line all by itself.
    auto *themes = new Flow(6);
    const QList<Look> &looks = Theme::looks();
    for (qsizetype i = 0; i < looks.size(); ++i) {
        if (i == (looks.size() + 1) / 2) {
            themes->breakLine();
        }
        const Look &look = looks.at(i);
        auto *swatch = new ThemeSwatch(look, themes);
        swatch->setChecked(Theme::currentId() == QLatin1String(look.id));
        connect(swatch, &QAbstractButton::clicked, this, [this, swatch, id = QString::fromLatin1(look.id)] {
            Q_EMIT themeChosen(id, swatch->mapToGlobal(QPoint(32, 32)));
        });
        themes->add(swatch);
    }

    auto *accent = new ColourRow(tr("Accent colour"), tr("The one of the theme"), &Theme::chosen);
    accent->setChosen(Theme::chosenAccent());
    connect(accent, &ColourRow::chosen, this, &SettingsPage::accentChosen);
    auto *icon = new ColourRow(tr("Colour of the icon"), tr("The same as the accent"), &Theme::now);
    icon->setChosen(Theme::chosenIconColour());
    connect(icon, &ColourRow::chosen, this, &SettingsPage::iconColourChosen);

    auto *view = new Segmented({tr("Tiles"), tr("Rows")});
    view->setCurrent(m_settings->soundView() == QLatin1String("rows") ? 1 : 0);
    connect(view, &Segmented::chosen, this, [this](int chosen) {
        const QString id = chosen == 1 ? QStringLiteral("rows") : QStringLiteral("tiles");
        m_settings->setSoundView(id);
        m_preview->setRows(chosen == 1);
        Q_EMIT soundViewChanged(id);
    });
    view->setAccessibleName(tr("Show the sounds as"));

    return sheetOf({m_preview, block(tr("Theme"), {}, themes), block(tr("Accent colour"), {}, accent),
                    block(tr("Colour of the icon"), tr("In the title of the window, in the task bar and in the tray"),
                          icon, new MarkPreview),
                    new SettingRow(tr("Show the sounds as"), {}, {view}, this)});
}

QWidget *SettingsPage::programPage()
{
    auto *language = new Choice(tr("Language"));
    language->addItem(tr("As in the system"), QString());
    // The names of the languages are not translated: somebody who has landed
    // in one they cannot read has to be able to find their own.
    language->addItem(QStringLiteral("English"), QStringLiteral("en"));
    language->addItem(QStringLiteral("Русский"), QStringLiteral("ru"));
    language->setCurrentIndex(std::max(0, language->findData(m_settings->language())));
    connect(language, &QComboBox::currentIndexChanged, this, [this, language] {
        m_settings->setLanguage(language->currentData().toString());
        Q_EMIT message(tr("The language changes the next time Pipecast starts"));
    });
    auto *tray = new Switch(tr("Keep running when the window is closed"));
    tray->setChecked(m_settings->keepInTray());
    connect(tray, &QAbstractButton::toggled, this, [this](bool on) { m_settings->setKeepInTray(on); });
    m_autostart = new Switch(tr("Start together with the system"));
    m_autostart->setChecked(Autostart::isOn());
    connect(m_autostart, &QAbstractButton::clicked, this, [this](bool on) {
        QString error;
        if (!Autostart::set(on, &error)) {
            m_autostart->setChecked(!on);
            Q_EMIT message(error);
        }
    });
    m_progress = new Progress(tr("How much of the new version is built"));
    m_aboutIt = new Button(QString());
    m_update = new Button(tr("Check for updates"));
    for (Button *button : {m_aboutIt, m_update}) {
        button->setHeight(38);
    }
    m_progress->hide();
    m_aboutIt->hide();
    connect(m_update, &QAbstractButton::clicked, this, &SettingsPage::pressUpdate);
    connect(m_aboutIt, &QAbstractButton::clicked, this, [this] {
        QDesktopServices::openUrl(m_updater->stage() == Updater::Stage::Failed
                                      ? QUrl::fromLocalFile(Updater::logPath()) : UpdateChecker::releasePage());
    });
    m_version = new SettingRow(tr("Version %1").arg(UpdateChecker::currentVersion()), {},
                               {m_progress, m_aboutIt, m_update}, this);
    return sheetOf({new SettingRow(tr("Language"), {}, {language}, this),
                    new SettingRow(tr("Start together with the system"),
                                   tr("Without a window, in the tray. The keys work at once"), {m_autostart}, this),
                    new SettingRow(tr("Keep running when the window is closed"),
                                   tr("The keys go on working; the icon in the tray brings the window back"),
                                   {tray}, this),
                    m_version});
}

void SettingsPage::followUpdates(UpdateChecker *checker, Updater *updater)
{
    m_checker = checker;
    m_updater = updater;
    connect(checker, &UpdateChecker::updateAvailable, this, &SettingsPage::refreshUpdate);
    connect(checker, &UpdateChecker::upToDate, this, &SettingsPage::refreshUpdate);
    connect(checker, &UpdateChecker::noReleases, this, &SettingsPage::refreshUpdate);
    connect(checker, &UpdateChecker::failed, this, &SettingsPage::refreshUpdate);
    connect(updater, &Updater::changed, this, &SettingsPage::refreshUpdate);
}

bool SettingsPage::showsUpdate() const { return m_version->isVisible(); }

/// One line for everything there is about versions, from "is there a newer one"
/// to "restart": what goes on is told where it has been set going.
void SettingsPage::refreshUpdate()
{
    using Stage = Updater::Stage;
    const Stage stage = m_updater->stage();
    const bool found = stage == Stage::Resting && !m_checker->newer().isEmpty();
    const bool asking = stage == Stage::Resting && m_checker->isRunning();
    const bool alone = m_updater->kind() != Updater::Kind::Unknown;

    QString title = tr("Version %1").arg(UpdateChecker::currentVersion());
    QString note;
    QString act = tr("Cancel");
    QString about;
    if (m_updater->isBusy()) {
        title = tr("Updating to %1").arg(m_updater->version());
    }
    switch (stage) {
    case Stage::Resting:
        act = asking ? tr("Checking…") : tr("Check for updates");
        if (found) {
            title = tr("Version %1 is out").arg(m_checker->newer());
            note = alone ? tr("This is %1").arg(UpdateChecker::currentVersion())
                         : tr("Bring it up to date the way it was installed");
            act = tr("Update");
            about = tr("What is new");
        }
        break;
    case Stage::Fetching:
        note = tr("Fetching it");
        break;
    case Stage::Preparing:
        note = tr("Getting ready to build");
        break;
    case Stage::Building:
        note = tr("Building it: %1 %").arg(m_updater->percent());
        break;
    case Stage::Password:
        note = m_updater->wanted().isEmpty()
                   ? tr("The system asks for your password")
                   : tr("The system asks for your password: the build needs %1").arg(m_updater->wanted());
        break;
    case Stage::Installing:
        note = tr("Putting it in its place");
        break;
    case Stage::Done:
        title = tr("Version %1 is installed").arg(m_updater->version());
        note = tr("It starts working after a restart");
        act = tr("Restart");
        break;
    case Stage::Failed:
        title = tr("The update did not work");
        note = m_updater->trouble();
        act = tr("Try again");
        about = tr("Details");
        break;
    }

    m_version->setTitle(title);
    m_version->setNote(note);
    m_progress->setVisible(m_updater->isBusy());
    m_progress->setPercent(stage == Stage::Building ? m_updater->percent()
                           : stage == Stage::Password || stage == Stage::Installing ? 100 : 0);
    m_aboutIt->setVisible(!about.isEmpty());
    m_aboutIt->setText(about);
    // As wide as it was while it only says that it is looking. It stands at the
    // right edge, and with the shorter word in it it drew itself together.
    m_update->setMinimumWidth(asking ? m_update->width() : 0);
    m_update->setVisible(alone || !found);
    m_update->setEnabled(!asking && stage != Stage::Installing);
    m_update->setKind((found || stage == Stage::Done) && alone ? Button::Kind::Solid : Button::Kind::Tile);
    if (m_update->text() != act) {
        m_update->setText(act);
        m_turned.start();
    }
}

void SettingsPage::pressUpdate()
{
    // It means something else by now than when the finger set out for it: the
    // second of two quick presses on "Check" must not be the first on "Update".
    if (m_turned.isValid() && m_turned.elapsed() < 350) {
        return;
    }
    switch (m_updater->stage()) {
    case Updater::Stage::Done:
        Q_EMIT restartRequested();
        break;
    case Updater::Stage::Failed:
        m_updater->start(m_updater->version());
        break;
    case Updater::Stage::Resting:
        if (m_checker->newer().isEmpty()) {
            Q_EMIT updateCheckRequested();
            refreshUpdate();
        } else {
            m_updater->start(m_checker->newer());
        }
        break;
    default:
        m_updater->cancel();
        break;
    }
}

// ---------------------------------------------------------------------------
// The microphone
// ---------------------------------------------------------------------------

void SettingsPage::refreshMicrophone()
{
    const VirtualMic::Status status = m_mic->lastStatus();
    m_way->setStatus(status);
    // Said only when something is wrong, and the button is there only when it
    // can help. While everything works, the drawing says so.
    m_broken->setTitle(VirtualMic::describe(status));
    m_broken->setVisible(status == VirtualMic::Status::Missing || status == VirtualMic::Status::NoPassthrough);
}

void SettingsPage::refreshSources()
{
    const QString configured = VirtualMic::configuredSource();
    const QSignalBlocker blocker(m_source);
    m_source->clear();
    bool plainWithProcessedAround = false;
    bool anyProcessed = false;
    for (const VirtualMic::SourceInfo &source : VirtualMic::inputSources()) {
        m_source->addItem(source.processed ? tr("%1, processed").arg(source.description)
                                           : source.description, source.name);
        anyProcessed = anyProcessed || source.processed;
        plainWithProcessedAround = plainWithProcessedAround
                                || (source.name == configured && !source.processed);
    }
    const int index = m_source->findData(configured);
    if (index >= 0) {
        m_source->setCurrentIndex(index);
        // For six months raw audio from the hardware once went to the others
        // while its owner listened to themselves processed. A silent
        // substitution like that must never be possible again.
        m_sourceRow->setNote(plainWithProcessedAround && anyProcessed
            ? tr("You have a processed one too, but they hear this one") : QString());
    } else if (configured.isEmpty()) {
        // As an entry rather than as an empty field with a remark under it:
        // it is what is in force now.
        m_source->insertItem(0, tr("Whatever the system uses"), QString());
        m_source->setCurrentIndex(0);
        m_sourceRow->setNote({});
    } else {
        m_source->addItem(tr("%1, not found").arg(configured), configured);
        m_source->setCurrentIndex(m_source->count() - 1);
        m_sourceRow->setNote(tr("It is not connected right now, and they do not hear your voice"));
    }
    m_way->setSource(m_source->currentText());
    m_source->updateGeometry();
    m_confirm->hide();
}

void SettingsPage::changeSource()
{
    const QString name = m_source->currentData().toString();
    const QString before = VirtualMic::configuredSource();
    const QString title = m_source->currentText();
    m_confirm->hide();
    QString error;
    if (VirtualMic::setConfiguredSource(name, &error) && VirtualMic::restartBridge(&error)) {
        Q_EMIT message(tr("The voice now comes from \"%1\"").arg(title));
    } else {
        // The voice goes on coming from where it did, and that is what has to
        // be written down and shown.
        VirtualMic::setConfiguredSource(before, nullptr);
        QMessageBox::warning(this, tr("It did not work"), error);
    }
    refreshSources();
    Q_EMIT microphoneChanged();
}

void SettingsPage::repair()
{
    const auto answer = QMessageBox::question(this, tr("Repair the microphone"),
        tr("Install the services of the virtual microphone again?\n\n"
           "The sound will not be interrupted: PipeWire is not restarted."),
        QMessageBox::Yes | QMessageBox::No);
    if (answer != QMessageBox::Yes) {
        return;
    }
    QString error;
    if (m_mic->install(VirtualMic::defaultSource(), &error)) {
        Q_EMIT message(tr("Done. Choose \"Pipecast Microphone\" in Discord or in a game"));
        Q_EMIT microphoneChanged();
    } else {
        QMessageBox::warning(this, tr("It did not work"), error);
    }
    refreshMicrophone();
}

// ---------------------------------------------------------------------------
// The keys
// ---------------------------------------------------------------------------

void SettingsPage::refreshKeys()
{
    const bool installed = HotkeyClient::serviceInstalled();
    const bool live = m_hotkeys && m_hotkeys->isConnected();
    // While it works there is nothing to say about it.
    m_service->setVisible(!live);
    if (!live) {
        m_service->setTitle(installed ? tr("The key service does not answer")
                                      : tr("The keys need a small service"));
        m_service->setNote(installed ? HotkeyClient::statusCommand() : HotkeyClient::installCommand());
    }
    m_keyArea->setEnabled(live);

    const QHash<QString, QString> bindings = m_settings->hotkeyBindings();
    for (auto it = m_actionKeys.constBegin(); it != m_actionKeys.constEnd(); ++it) {
        it.value()->setKey(keyText(bindings.value(it.key())));
        m_actionClear.value(it.key())->setVisible(bindings.contains(it.key()));
    }

    while (QLayoutItem *item = m_soundKeys->takeAt(0)) {
        if (QWidget *row = item->widget()) {
            row->hide();
            row->deleteLater();
        }
        delete item;
    }
    struct Bound { QString id; QString name; QString combo; };
    QList<Bound> bound;
    const QString prefix = QString::fromLatin1(kSoundActionPrefix);
    for (auto it = bindings.constBegin(); it != bindings.constEnd(); ++it) {
        if (it.key().startsWith(prefix)) {
            const QString name = soundName ? soundName(it.key().mid(prefix.size())) : QString();
            // The file may be gone for a while and come back; the key waits
            // for it, but there is nothing to show meanwhile.
            if (!name.isNull()) {
                bound.append({it.key(), name, it.value()});
            }
        }
    }
    std::sort(bound.begin(), bound.end(), [](const Bound &a, const Bound &b) {
        return keyText(a.combo).localeAwareCompare(keyText(b.combo)) < 0;
    });
    m_noSoundKeys->setVisible(bound.isEmpty());
    for (const Bound &b : std::as_const(bound)) {
        auto *key = new KeyButton;
        key->setKey(keyText(b.combo));
        connect(key, &QAbstractButton::clicked, this,
                [this, id = b.id, name = b.name] { Q_EMIT keyRequested(id, name); });
        auto *clear = new Button(Icon::Close, tr("Take the key away"));
        clear->setHeight(34);
        connect(clear, &QAbstractButton::clicked, this, [this, id = b.id] {
            // Not from inside the press: the row is rebuilt by it.
            QTimer::singleShot(0, this, [this, id] { m_settings->bindKey(id, {}); });
        });
        auto *row = new SettingRow(b.name, {}, {key, clear}, m_keyArea, 46);
        m_soundKeys->addWidget(row);
    }
}

} // namespace sp
