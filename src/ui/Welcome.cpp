#include "ui/Welcome.h"

#include "audio/AudioData.h"
#include "audio/Spectrum.h"
#include "audio/VirtualMic.h"
#include "core/Settings.h"
#include "core/Terminal.h"
#include "input/HotkeyClient.h"
#include "input/KeyNames.h"
#include "input/KeyService.h"
#include "ui/Controls.h"
#include "ui/Equalizer.h"
#include "ui/Frames.h"
#include "ui/PageStack.h"
#include "ui/SettingRow.h"
#include "ui/Theme.h"
#include "ui/ThemeRow.h"
#include "ui/VoiceWay.h"

#include <QBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>
#include <vector>

namespace sp {
namespace {

constexpr int kEdge = 20;
constexpr int kColumn = 640;     ///< as wide as the words may become
constexpr int kNarrowPage = 560;
constexpr int kRunMs = 1100;     ///< the light through the lamps
constexpr int kVoiceMs = 6000;   ///< by then the voice is there, or is not coming
constexpr int kServiceMs = 5000; ///< the same for the key service

/// What a step is about, made as the mark of the program is made: a sign on a
/// square. The first one is about the program, and has the mark itself.
class Sign : public QWidget {
public:
    Sign(std::optional<Icon> icon, QWidget *parent) : QWidget(parent), m_icon(icon) { setFixedSize(58, 58); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF box = rect();
        if (!m_icon) {
            Icons::logo(painter, box);
            return;
        }
        const Look &l = Theme::now();
        Draw::round(painter, box, box.width() * 0.2, l.tile);
        Icons::paint(painter, *m_icon, box.adjusted(13, 13, -13, -13), Theme::visibleOn(l.accent, l.tile, 3));
    }

private:
    std::optional<Icon> m_icon;
};

/// A drawing with some air under it.
QWidget *spaced(QWidget *drawing)
{
    auto *holder = new QWidget;
    auto *layout = new QVBoxLayout(holder);
    layout->setContentsMargins(0, 0, 0, 10);
    layout->addWidget(drawing);
    return holder;
}

/// A sound that runs from the lowest note to the highest, for the eye only: it is
/// what old amplifiers did with their lamps when they were switched on. `time`: 0…1.
std::vector<float> runOfLight(qreal time)
{
    std::vector<float> samples(Spectrum::kFrames);
    const double loud = 0.3 * std::sin(std::numbers::pi * std::clamp(time, 0.0, 1.0));
    const double middle = 50 * std::pow(280.0, time);
    // Several notes beside one another: a hill of light, where one alone would be
    // a needle.
    for (const auto &[apart, part] : {std::pair{0.6, 0.3}, {0.78, 0.7}, {1.0, 1.0}, {1.28, 0.7}, {1.66, 0.3}}) {
        const double turn = 2 * std::numbers::pi * std::min(middle * apart, 20000.0) / kSampleRate;
        for (size_t i = 0; i < samples.size(); ++i) {
            samples[i] += float(loud * part * std::sin(turn * double(i)));
        }
    }
    return samples;
}

} // namespace

// ---------------------------------------------------------------------------
// What it is made of
// ---------------------------------------------------------------------------

/// A step in the row at the foot. The open one is drawn out.
class Welcome::Dot : public QAbstractButton {
public:
    Dot(const QString &name, QWidget *parent) : QAbstractButton(parent)
    {
        setAccessibleName(name);
        setToolTip(name);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setFixedSize(30, 30);
    }
    void setOpen(bool open) { m_open.to(open ? 1 : 0); }

protected:
    void enterEvent(QEnterEvent *event) override { m_hover.to(1); QAbstractButton::enterEvent(event); }
    void leaveEvent(QEvent *event) override { m_hover.to(0); QAbstractButton::leaveEvent(event); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Look &l = Theme::now();
        const qreal open = m_open.value();
        const qreal wide = 8 + 14 * open;
        const QRectF body((width() - wide) / 2, height() / 2.0 - 4, wide, 8);
        Draw::round(painter, body, 4, Theme::mix(l.groove, l.text, 0.6 * m_hover.value()));
        if (open > 0) {
            Draw::round(painter, body, 4, Theme::accentFill(body, [open](const QColor &colour) {
                return Theme::faded(colour, open);
            }));
        }
        if (hasFocus()) {
            Draw::focus(painter, rect().adjusted(1, 5, -1, -5), 7);
        }
    }

private:
    Motion m_open{this, 180};
    Motion m_hover{this};
};

/// What a key does, drawn as the way of the voice is: the key, and what comes of
/// it. It goes down with the real one.
class Welcome::KeyWay : public QWidget {
public:
    KeyWay() { setFixedHeight(92); }

    void show(bool served, const QString &key)
    {
        m_served ? m_open.to(served ? 1 : 0) : m_open.jump(served ? 1 : 0);
        m_served = true;
        m_key = key;
        update();
    }
    void press()
    {
        // Down at once, and up again in its own time: one has already let go of it.
        for (Motion *motion : {&m_down, &m_lit}) {
            motion->jump(1);
            motion->to(0);
        }
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Look &l = Theme::now();
        const qreal gap = std::clamp(width() * 0.1, 34.0, 64.0);
        const QString caption = m_key.isEmpty() ? QStringLiteral("?") : m_key;
        const int key = Draw::bigKeyWidth(caption, width() / 2);
        Draw::bigKey(painter, QRectF(1, 6, key, 74), caption, m_down.value(), m_lit.value(), l.line,
                     m_key.isEmpty() ? l.mute : l.text);
        Draw::way(painter, key + 9, key + gap - 7, height() / 2.0, m_open.value());

        const QRectF box(key + gap, 0, width() - key - gap, height());
        Draw::round(painter, box, 8, l.tile);
        if (m_lit.value() > 0) {
            Draw::outline(painter, box, 8, Theme::faded(l.accent, m_lit.value()), 2);
        }
        Icons::paint(painter, Icon::Stop, QRectF(box.center().x() - 13, 11, 26, 26), l.text);
        const QRect room = box.adjusted(8, 41, -8, 0).toRect();
        const auto line = [&](int top, int tall, const QFont &font, const QColor &ink, const QString &text) {
            painter.setFont(font);
            painter.setPen(ink);
            painter.drawText(QRect(room.left(), room.top() + top, room.width(), tall), Qt::AlignCenter,
                             QFontMetrics(font).elidedText(text, Qt::ElideRight, room.width()));
        };
        line(0, 22, Theme::title(16), l.text, Welcome::tr("Stop everything"));
        line(22, 18, Theme::text(13), l.mute, Welcome::tr("all sounds at once"));
    }

private:
    QString m_key;
    bool    m_served = false; ///< it has been said once how things are
    Motion  m_open{this, 420};
    Motion  m_down{this, 260};
    Motion  m_lit{this, 800, QEasingCurve::InCubic}; ///< it stays, and then goes out
};

/// A way to the first sounds. It leads out into the program.
class Welcome::Door : public QAbstractButton {
public:
    Door(Icon icon, const QString &name, const QString &about, QWidget *parent)
        : QAbstractButton(parent), m_icon(icon), m_about(about)
    {
        setText(name);
        setAccessibleName(name);
        setAccessibleDescription(about);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setLying(false);
    }
    /// One under the other they lie, side by side they stand.
    void setLying(bool lying)
    {
        m_lying = lying;
        setFixedHeight(lying ? 66 : 124);
    }
    QSize sizeHint() const override { return {120, height()}; }

protected:
    void enterEvent(QEnterEvent *event) override { m_hover.to(1); QAbstractButton::enterEvent(event); }
    void leaveEvent(QEvent *event) override { m_hover.to(0); QAbstractButton::leaveEvent(event); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Look &l = Theme::now();
        const qreal in = isDown() ? 1.5 : 0;
        const QRectF box = QRectF(rect()).adjusted(in, in, -in, -in);
        Draw::round(painter, box, 8, Theme::mix(l.tile, l.hover, m_hover.value()));
        const QColor ink = Theme::mix(l.mute, Theme::visibleOn(l.accent, l.tile, 3), m_hover.value());
        const int left = m_lying ? 56 : 14;
        const int top = m_lying ? 11 : 48;
        Icons::paint(painter, m_icon, m_lying ? QRectF(15, (height() - 26) / 2.0, 26, 26) : QRectF(13, 13, 27, 27), ink);
        const QRect words(left, top, width() - left - 12, height() - top);
        const int taken = Draw::text(painter, words, text(), Theme::title(18), l.text, 1);
        Draw::text(painter, words.adjusted(0, taken + 1, 0, 0), m_about, Theme::text(14), l.mute, m_lying ? 1 : 2);
        if (hasFocus()) {
            Draw::focus(painter, rect(), 8);
        }
    }

private:
    Icon    m_icon;
    QString m_about;
    bool    m_lying = false;
    Motion  m_hover{this};
};

// ---------------------------------------------------------------------------
// Putting it together
// ---------------------------------------------------------------------------

Welcome::Welcome(Settings *settings, VirtualMic *mic, HotkeyClient *hotkeys, KeyService *service, QWidget *over)
    : QWidget(over)
    , m_settings(settings)
    , m_mic(mic)
    , m_hotkeys(hotkeys)
    , m_service(service)
{
    setFocusPolicy(Qt::StrongFocus);
    // The whole program lies underneath, and none of it is to be painted.
    setAttribute(Qt::WA_OpaquePaintEvent);

    m_lamps = new Equalizer(Equalizer::Kind::Wall, this);
    m_lamps->setBehind([] { return Theme::now().ground; });
    m_pages = new PageStack(this);
    auto *themes = new ThemeRow;
    connect(themes, &ThemeRow::chosen, this, &Welcome::themeChosen);
    m_sheets = {sheet({}, tr("Welcome to Pipecast"), tr("First its look. It can be changed at any time"), {themes}),
                microphoneSheet(), keySheet(), soundSheet()};
    for (QWidget *page : std::as_const(m_sheets)) {
        m_pages->addPage(page);
    }

    const QString names[] = {tr("Look"), tr("Microphone"), tr("Keys"), tr("Sounds")};
    for (int i = 0; i < int(std::size(names)); ++i) {
        auto *dot = new Dot(names[i], this);
        connect(dot, &QAbstractButton::clicked, this, [this, i] { go(i); });
        m_dots.append(dot);
    }
    m_skip = new Button(tr("Skip"), this, Button::Kind::Quiet);
    connect(m_skip, &QAbstractButton::clicked, this, [this] { Q_EMIT finished(false); });
    m_next = new Button(tr("Next"), this, Button::Kind::Solid);
    connect(m_next, &QAbstractButton::clicked, this, &Welcome::next);

    // --- how things are, and when that changes ------------------------------
    connect(m_mic, &VirtualMic::statusChanged, this, [this](VirtualMic::Status status) {
        refreshMicrophone();
        if (status == VirtualMic::Status::Ready && m_step == Microphone) {
            flourish();
        }
    });
    connect(m_mic, &VirtualMic::listenersChanged, this, [this] {
        refreshMicrophone();
        if (!std::exchange(m_wasHeard, !m_mic->listeners().isEmpty()) && m_wasHeard && m_step == Microphone) {
            flourish();
        }
    });
    connect(m_mic, &VirtualMic::sourcesChanged, this, [this] {
        refreshSources();
        refreshMicrophone(); // there may be something to set it up with by now
    });
    connect(m_mic, &VirtualMic::installed, this, [this](const QString &trouble) {
        if (std::exchange(m_micAsked, false)) {
            m_micTrouble = lastLine(trouble);
        }
        refreshMicrophone();
    });
    connect(m_hotkeys, &HotkeyClient::connected, this, [this] {
        refreshKeys();
        if (m_step == Keys) {
            flourish();
        }
    });
    connect(m_hotkeys, &HotkeyClient::disconnected, this, &Welcome::refreshKeys);
    connect(m_hotkeys, &HotkeyClient::activated, this, [this](const QString &action) {
        if (action != QLatin1String(kStopAllAction)) {
            return;
        }
        m_keyWay->press();
        if (!std::exchange(m_keyTried, true) && m_step == Keys) {
            refreshKeys();
            flourish();
        }
    });
    connect(m_settings, &Settings::hotkeysChanged, this, [this] {
        m_keyTried = false; // it may be another one by now
        refreshKeys();
    });
    connect(m_service, &KeyService::changed, this, [this] {
        if (!m_service->isBusy() && m_service->trouble().isEmpty()) {
            m_served.start();
            QTimer::singleShot(kServiceMs + 50, this, &Welcome::refreshKeys);
        }
        refreshKeys();
    });

    over->installEventFilter(this);
    over->window()->installEventFilter(this);
    setGeometry(over->rect());
    go(Appearance);
}

Welcome::~Welcome() = default;

QWidget *Welcome::sheet(std::optional<Icon> sign, const QString &title, const QString &about,
                        const QList<QWidget *> &rows)
{
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFocusPolicy(Qt::NoFocus);
    auto *body = new QWidget(scroll);
    scroll->setWidget(body);
    auto *across = new QHBoxLayout(body);
    across->setContentsMargins(kEdge, 0, kEdge, 0);
    across->setSpacing(0);
    auto *column = new QWidget(body);
    column->setMaximumWidth(kColumn);
    across->addStretch(1);
    across->addWidget(column, 1000);
    across->addStretch(1);

    auto *layout = new QVBoxLayout(column);
    layout->setSpacing(0);
    m_columns.append(layout);
    auto *head = new QHBoxLayout;
    head->setSpacing(16);
    head->addWidget(new Sign(sign, column), 0, Qt::AlignTop);
    auto *text = new QVBoxLayout;
    text->setSpacing(2);
    auto *name = words(title, column);
    name->setFont(Theme::title(28));
    text->addWidget(name);
    text->addWidget(words(about, column, true));
    text->addStretch(1);
    head->addLayout(text, 1);
    layout->addLayout(head);
    layout->addSpacing(20);
    for (QWidget *row : rows) {
        layout->addWidget(row);
    }
    layout->addStretch(1);
    return scroll;
}

QWidget *Welcome::microphoneSheet()
{
    m_way = new VoiceWay;
    auto *way = spaced(m_way);
    m_source = new Choice(tr("The voice is taken from"));
    m_source->setMaximumWidth(300);
    connect(m_source, &QComboBox::activated, this, &Welcome::chooseSource);
    m_sourceRow = new SettingRow(tr("The voice is taken from"), {}, {m_source}, this, 58);
    m_micButton = new Button(QString());
    connect(m_micButton, &QAbstractButton::clicked, this, [this] {
        m_micTrouble.clear();
        m_micAsked = true;
        m_mic->install(m_source->currentData().toString());
        refreshMicrophone();
    });
    m_micRow = new SettingRow({}, {}, {m_micButton}, this, 68);
    return sheet(Icon::Mic, tr("The others hear you and the sounds"),
                 tr("To Discord and to games it is an ordinary microphone"), {way, m_sourceRow, m_micRow});
}

QWidget *Welcome::keySheet()
{
    m_keyWay = new KeyWay;
    auto *way = spaced(m_keyWay);
    m_keyButton = new Button(QString());
    connect(m_keyButton, &QAbstractButton::clicked, this, [this] {
        if (m_hotkeys->isConnected()) {
            Q_EMIT keyRequested(QString::fromLatin1(kStopAllAction), tr("Stop everything"));
        } else {
            m_served.invalidate();
            m_service->install();
        }
    });
    m_keyRow = new SettingRow({}, {}, {m_keyButton}, this, 68);
    m_keyRow->noteLabel()->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return sheet(Icon::Key, tr("Keys work in any window, even in a game"),
                 tr("A press starts a sound, and the key goes on typing as it did"), {way, m_keyRow});
}

QWidget *Welcome::soundSheet()
{
    auto *row = new QWidget;
    m_doorRow = new QBoxLayout(QBoxLayout::LeftToRight, row);
    m_doorRow->setContentsMargins(0, 0, 0, 0);
    m_doorRow->setSpacing(8);
    const auto door = [&](Icon icon, const QString &name, const QString &about, auto signal) {
        auto *one = new Door(icon, name, about, row);
        connect(one, &QAbstractButton::clicked, this, signal);
        m_doorRow->addWidget(one, 1);
        m_doors.append(one);
    };
    door(Icon::Get, tr("From the catalog"), tr("Thousands of ready ones, with a preview"), &Welcome::catalogWanted);
    door(Icon::Note, tr("From the computer"), tr("mp3, wav, ogg, flac and others"), &Welcome::filesWanted);
    door(Icon::Folder, tr("A whole folder"), tr("Its subfolders become categories"), &Welcome::folderWanted);
    return sheet(Icon::Note, tr("Now add some sounds"),
                 tr("Files can also be dropped on the window at any time"), {row});
}

// ---------------------------------------------------------------------------
// Going through it
// ---------------------------------------------------------------------------

void Welcome::go(int step)
{
    m_step = Step(std::clamp(step, 0, int(m_sheets.size()) - 1));
    refresh();
    m_pages->show(m_sheets.at(m_step));
    for (int i = 0; i < int(m_dots.size()); ++i) {
        m_dots.at(i)->setOpen(i == m_step);
    }
    m_skip->setVisible(m_step != Sounds);
    m_next->setText(m_step == Sounds ? tr("Done") : tr("Next"));
    arrange();
    setFocus();
}

void Welcome::next()
{
    if (m_step == Sounds) {
        Q_EMIT finished(true);
    } else {
        go(m_step + 1);
    }
}

void Welcome::refresh()
{
    refreshSources();
    refreshMicrophone();
    refreshKeys();
    refreshSounds();
}

void Welcome::point()
{
    m_pressMe = m_next;
    if (m_step == Microphone && m_micButton->isVisibleTo(m_micRow) && m_source->count() > 0) {
        m_pressMe = m_micButton; // also while it is at work: the next press is not to skip it
    } else if (m_step == Keys && m_keyButton->isVisibleTo(m_keyRow)
               && (!m_hotkeys->isConnected()
                   || !m_settings->hotkeyBindings().contains(QString::fromLatin1(kStopAllAction)))) {
        m_pressMe = m_keyButton;
    }
    // Without a single sound, one of the three ways to them is what is to be pressed.
    const bool doors = m_step == Sounds && soundCount && soundCount() == 0;
    m_next->setKind(m_pressMe == m_next && !doors ? Button::Kind::Solid : Button::Kind::Tile);
    m_micButton->setKind(Button::Kind::Solid);
    m_keyButton->setKind(m_pressMe == m_keyButton ? Button::Kind::Solid : Button::Kind::Tile);
}

// ---------------------------------------------------------------------------
// The microphone
// ---------------------------------------------------------------------------

void Welcome::refreshSources()
{
    if (m_step != Microphone) {
        return; // asking the system takes a moment, and nobody would see the answer
    }
    const QList<VirtualMic::SourceInfo> sources = VirtualMic::inputSources();
    const QString chosen = m_source->count() > 0 && VirtualMic::configuredSource().isEmpty()
                         ? m_source->currentData().toString() : VirtualMic::sourceToUse(sources);
    const QSignalBlocker blocker(m_source);
    m_source->clear();
    for (const VirtualMic::SourceInfo &source : sources) {
        m_source->addItem(source.processed ? tr("%1, processed").arg(source.description) : source.description,
                          source.name);
    }
    int index = m_source->findData(chosen);
    if (index < 0 && !VirtualMic::configuredSource().isEmpty()) {
        // It is away just now. Another one in its place without a word is how the
        // wrong voice once went out for six months.
        m_source->addItem(tr("%1, not found").arg(chosen), chosen);
        index = m_source->count() - 1;
    }
    m_source->setCurrentIndex(std::max(0, index));
    m_source->setVisible(m_source->count() > 0);
    m_sourceRow->setNote(m_source->count() > 0 ? QString() : tr("There is no microphone yet. Plug one in"));
    m_way->setSource(m_source->count() > 0 ? m_source->currentText() : tr("No microphone"));
    m_source->updateGeometry();
}

void Welcome::chooseSource()
{
    const QString name = m_source->currentData().toString();
    m_way->setSource(m_source->currentText());
    const VirtualMic::Status status = m_mic->lastStatus();
    const bool here = status == VirtualMic::Status::Ready || status == VirtualMic::Status::NoPassthrough;
    if (!here || name == VirtualMic::configuredSource()) {
        return; // it is asked for when the microphone is put in place
    }
    QString trouble;
    m_micTrouble.clear();
    if (VirtualMic::changeSource(name, &trouble)) {
        m_voiceAsked.start();
        QTimer::singleShot(kVoiceMs + 50, this, &Welcome::refreshMicrophone);
    } else {
        m_micTrouble = lastLine(trouble);
        refreshSources();
    }
    refreshMicrophone();
}

void Welcome::refreshMicrophone()
{
    using Status = VirtualMic::Status;
    const Status status = m_mic->lastStatus();
    const QStringList listeners = m_mic->listeners();
    m_way->setStatus(status);
    m_way->setListeners(listeners);

    const bool waiting = m_mic->isInstalling() || (m_voiceAsked.isValid() && m_voiceAsked.elapsed() < kVoiceMs);
    QString title;
    QString note;
    QString button;
    switch (status) {
    case Status::Unknown:
        break;
    case Status::NoPipeWire:
        title = VirtualMic::describe(status);
        break;
    case Status::Missing:
        title = waiting ? tr("Setting up the microphone") : tr("Such a microphone has to be set up once");
        note = waiting ? QString() : tr("It takes a few seconds and no password");
        button = tr("Set it up");
        break;
    case Status::NoPassthrough:
        title = waiting ? tr("Connecting the voice") : VirtualMic::describe(status);
        button = tr("Repair");
        break;
    case Status::Ready:
        title = listeners.isEmpty() ? tr("Now choose it as the microphone in Discord or in a game")
                                    : tr("Everything is in its place");
        note = listeners.isEmpty() ? tr("There it is called Pipecast Microphone")
                                   : tr("%1 is listening to it already").arg(listeners.join(QStringLiteral(", ")));
        break;
    }
    if (!m_micTrouble.isEmpty() && status != Status::Ready && !waiting) {
        note = tr("It did not work: %1").arg(m_micTrouble);
        button = tr("Once more");
    }
    m_micRow->setTitle(title);
    m_micRow->setNote(note);
    m_micButton->setText(button);
    m_micButton->setVisible(!button.isEmpty());
    m_micButton->setEnabled(!waiting && m_source->count() > 0);
    point();
    listen();
}

void Welcome::listen()
{
    using Status = VirtualMic::Status;
    const Status status = m_mic->lastStatus();
    const bool wanted = m_step == Microphone && isVisible() && !window()->isMinimized() && m_lamps->isVisible()
                     && (status == Status::Ready || status == Status::NoPassthrough);
    if (!wanted) {
        m_ears.stop();
    } else if (!m_ears.isRunning()) {
        m_ears.start();
    }
    m_lamps->setHint(wanted && status == Status::Ready ? tr("Say something: this is how they hear you") : QString());
    if (wanted) {
        feedLamps();
    }
}

bool Welcome::isLit() const { return m_run.isValid() && m_run.elapsed() < int(kRunMs * Motion::speed()); }

void Welcome::flourish()
{
    if (Motion::speed() > 0 && m_lamps->isVisible()) {
        m_run.start();
        feedLamps();
    }
}

void Welcome::feedLamps()
{
    Frames::pace().every(this, [this] {
        const bool seen = isVisible() && !window()->isMinimized();
        const auto n = float(Frames::sixtieths());
        if (seen && isLit()) {
            m_lamps->feed(runOfLight(m_run.elapsed() / (kRunMs * Motion::speed())).data(), n);
            return true;
        }
        if (seen && m_ears.isRunning()) {
            std::vector<float> heard(Spectrum::kFrames);
            m_ears.lastHeard(heard.data(), Spectrum::kFrames);
            m_lamps->feed(heard.data(), n);
            return true;
        }
        m_lamps->rest();
        return false;
    });
}

// ---------------------------------------------------------------------------
// The keys and the sounds
// ---------------------------------------------------------------------------

void Welcome::refreshKeys()
{
    const bool live = m_hotkeys->isConnected();
    const QString key = comboText(m_settings->hotkeyBindings().value(QString::fromLatin1(kStopAllAction)));
    m_keyWay->show(live, key);

    const bool answering = m_served.isValid() && m_served.elapsed() < kServiceMs;
    QString title;
    QString note;
    QString button;
    if (live) {
        title = key.isEmpty() ? tr("Let the first key stop every sound")
              : m_keyTried    ? tr("It works") : tr("Press %1, in any window").arg(key);
        note = key.isEmpty() ? tr("For when a sound turns out to be out of place")
             : m_keyTried    ? tr("Any sound gets a key of its own with the right mouse button")
                             : tr("The key on the screen goes down with it");
        button = key.isEmpty() ? tr("Choose a key") : tr("Another key");
    } else if (m_service->isBusy()) {
        title = tr("Waiting for the password");
        note = tr("The system asks for it in a window of its own");
        button = tr("Switch on");
    } else if (answering) {
        title = tr("Starting the key service");
        button = tr("Switch on");
    } else if (m_service->canInstall()) {
        title = !m_service->trouble().isEmpty() ? m_service->trouble()
              : HotkeyClient::serviceInstalled() || m_served.isValid() ? tr("The key service does not answer")
                                                                       : tr("The keys need a small service");
        note = tr("It reports the chosen keys and no others. The system asks for the password");
        button = m_service->trouble().isEmpty() ? tr("Switch on") : tr("Once more");
    } else {
        title = tr("The keys need a small service. It is switched on from a terminal");
        note = HotkeyClient::installCommand();
    }
    m_keyRow->setTitle(title);
    m_keyRow->setNote(note);
    m_keyButton->setText(button);
    m_keyButton->setVisible(!button.isEmpty());
    m_keyButton->setEnabled(live || (!m_service->isBusy() && !answering));
    point();
}

void Welcome::refreshSounds() { point(); }

// ---------------------------------------------------------------------------
// The window
// ---------------------------------------------------------------------------

void Welcome::arrange()
{
    const bool narrow = width() < kNarrowPage;
    if ((m_doorRow->direction() == QBoxLayout::TopToBottom) != narrow) {
        m_doorRow->setDirection(narrow ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
        for (Door *door : std::as_const(m_doors)) {
            door->setLying(narrow);
        }
    }
    // The words come first, and the lamps get what those leave.
    const int foot = height() - kFoot;
    int lamps = std::min(foot - (narrow ? 480 : 420), height() * 23 / 100);
    lamps = lamps < 90 ? 0 : lamps;
    // The title is in one place whichever step it is, and what comes under it goes
    // down as far as it needs. In the middle by itself, each stood somewhere else.
    const int above = std::max(20, (foot - lamps - (narrow ? 420 : 330)) * 45 / 100);
    for (QLayout *column : std::as_const(m_columns)) {
        column->setContentsMargins(0, above, 0, 12);
    }
    m_pages->setGeometry(0, 0, width(), foot - lamps);
    m_lamps->setGeometry(kEdge, foot - lamps, width() - kEdge * 2, lamps);
    m_lamps->setVisible(lamps > 0);

    const int middle = foot + kFoot / 2;
    m_skip->resize(m_skip->sizeHint());
    m_skip->move(kEdge - 16, middle - m_skip->height() / 2); // its words are at the edge
    m_next->resize(std::max(116, m_next->sizeHint().width()), m_next->sizeHint().height());
    m_next->move(width() - kEdge - m_next->width(), middle - m_next->height() / 2);
    int x = (width() - int(m_dots.size()) * 30) / 2;
    for (Dot *dot : std::as_const(m_dots)) {
        dot->move(x, middle - dot->height() / 2);
        x += dot->width();
    }
}

void Welcome::paintEvent(QPaintEvent *event) { QPainter(this).fillRect(event->rect(), Theme::now().ground); }

void Welcome::resizeEvent(QResizeEvent *)
{
    arrange();
    listen(); // the lamps come and go with the room there is
}

void Welcome::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    setFocus();
    refresh();
    if (!m_run.isValid()) {
        flourish();
    }
}

void Welcome::hideEvent(QHideEvent *event)
{
    m_ears.stop();
    QWidget::hideEvent(event);
}

bool Welcome::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Resize && watched == parentWidget()) {
        setGeometry(parentWidget()->rect());
    } else if (event->type() == QEvent::WindowStateChange) {
        listen();
    }
    return QWidget::eventFilter(watched, event);
}

void Welcome::mousePressEvent(QMouseEvent *event) { event->accept(); }

void Welcome::keyPressEvent(QKeyEvent *event)
{
    // None of it goes on to the window: a letter would land in the search, and
    // Delete would throw a sound away, with nobody seeing either.
    event->accept();
    if (event->isAutoRepeat()) {
        return;
    }
    switch (event->key()) {
    case Qt::Key_Escape:
        Q_EMIT finished(false);
        break;
    case Qt::Key_Return:
    case Qt::Key_Enter:
        m_pressMe->click();
        break;
    case Qt::Key_Right:
    case Qt::Key_PageDown:
        go(m_step + 1);
        break;
    case Qt::Key_Left:
    case Qt::Key_PageUp:
        go(m_step - 1);
        break;
    default:
        break;
    }
}

bool Welcome::focusNextPrevChild(bool next)
{
    // Tab would walk on into the program underneath, unseen.
    QList<QWidget *> stops;
    for (QWidget *w = nextInFocusChain(); w && w != this; w = w->nextInFocusChain()) {
        if (isAncestorOf(w) && w->isVisible() && w->isEnabled() && (w->focusPolicy() & Qt::TabFocus)) {
            stops.append(w);
        }
    }
    if (stops.isEmpty()) {
        return false;
    }
    const qsizetype count = stops.size();
    const qsizetype at = stops.indexOf(window()->focusWidget());
    const qsizetype to = at < 0 ? (next ? 0 : count - 1) : (at + (next ? 1 : count - 1)) % count;
    stops.at(to)->setFocus(next ? Qt::TabFocusReason : Qt::BacktabFocusReason);
    return true;
}

} // namespace sp
