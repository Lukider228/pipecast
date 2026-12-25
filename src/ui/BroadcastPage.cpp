#include "ui/BroadcastPage.h"

#include "audio/BroadcastRouter.h"
#include "ui/ClickableSlider.h"
#include "ui/HelpButton.h"
#include "ui/SourceCard.h"
#include "ui/Theme.h"

#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QToolButton>
#include <QTimer>
#include <QVBoxLayout>

namespace sp {
namespace {

/// The "on air" indicator: a pulsing dot. Green rather than red: red is
/// already taken in this interface for what is dangerous (the red button,
/// overload on the meter), and a working broadcast should not look like an
/// alarm.
class OnAirLamp : public QWidget {
public:
    explicit OnAirLamp(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFixedSize(14, 14);
        m_timer = new QTimer(this);
        m_timer->setInterval(40);
        connect(m_timer, &QTimer::timeout, this, [this] {
            m_phase += 0.06;
            update();
        });
    }

    void setLive(bool live)
    {
        m_live = live;
        updatePulse();
        update();
    }

protected:
    // No pulse for an empty room: the page may be closed, and the whole
    // window may be in the tray.
    void showEvent(QShowEvent *) override { updatePulse(); }
    void hideEvent(QHideEvent *) override { m_timer->stop(); }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        QColor color = m_live ? QColor(0x2E, 0xCC, 0x71) : palette().color(QPalette::Mid);
        if (m_live) {
            const double pulse = 0.55 + 0.45 * std::abs(std::sin(m_phase));
            color.setAlphaF(float(pulse));
        }

        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        painter.drawEllipse(rect().adjusted(2, 2, -2, -2));
    }

private:
    void updatePulse()
    {
        if (m_live && isVisible()) {
            m_timer->start();
        } else {
            m_timer->stop();
        }
    }

    QTimer *m_timer = nullptr;
    bool    m_live = false;
    double  m_phase = 0.0;
};

/// The volume strip is a meter rather than a slider: the volume is set by
/// the system, and here it is only visible.
class VolumeBar : public QWidget {
public:
    explicit VolumeBar(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFixedHeight(6);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    void setPercent(int percent)
    {
        if (m_percent != percent) {
            m_percent = percent;
            update();
        }
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        QColor track = palette().color(QPalette::Mid);
        track.setAlphaF(0.4f);
        painter.setPen(Qt::NoPen);
        painter.setBrush(track);
        painter.drawRoundedRect(rect(), 3, 3);

        const int filled = width() * std::clamp(m_percent, 0, 100) / 100;
        painter.setBrush(kAccentColor());
        painter.drawRoundedRect(QRect(0, 0, filled, height()), 3, 3);
    }

private:
    int m_percent = 0;
};

/// The broadcast level meter: a running history of peaks.
///
/// It shows amplitude over time rather than a spectrum — honestly, and
/// exactly what is wanted: you can see whether there is any signal at all
/// and whether it is hitting the ceiling. The right edge is now, and
/// further left are the past fractions of a second.
class LevelMeter : public QWidget {
public:
    explicit LevelMeter(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFixedHeight(38);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_history.fill(0.0f, kBars);
    }

    void push(float peak)
    {
        m_history.removeFirst();
        m_history.append(std::clamp(peak, 0.0f, 1.0f));
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        const int gap = 2;
        const double barWidth = double(width() - gap * (kBars - 1)) / kBars;

        for (int i = 0; i < kBars; ++i) {
            const float value = m_history.at(i);
            const int barHeight = std::max(2, int(value * height()));
            const QRectF bar(i * (barWidth + gap), height() - barHeight,
                             barWidth, barHeight);

            // Warmer nearer the ceiling: overload has to catch the eye.
            QColor color = kAccentColor();
            if (value > 0.9f) {
                color = QColor(0xE7, 0x4C, 0x3C);
            } else if (value > 0.7f) {
                color = QColor(0xF3, 0x9C, 0x12);
            }
            if (value < 0.02f) {
                color = palette().color(QPalette::Mid);
            }

            painter.fillRect(bar, color);
        }
    }

private:
    static constexpr int kBars = 48;
    QList<float> m_history;
};

} // namespace

BroadcastPage::BroadcastPage(BroadcastRouter *router, QWidget *parent)
    : QWidget(parent)
    , m_router(router)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(14);

    // --- the broadcast console ---------------------------------------------
    auto *console = new QFrame(this);
    console->setObjectName(QStringLiteral("broadcastConsole"));
    console->setStyleSheet(QStringLiteral(R"(
        QFrame#broadcastConsole {
            border: 1px solid palette(mid);
            border-radius: 12px;
            background: palette(alternate-base);
        }
    )"));

    auto *consoleLayout = new QGridLayout(console);
    consoleLayout->setContentsMargins(16, 14, 16, 14);
    consoleLayout->setHorizontalSpacing(12);
    consoleLayout->setVerticalSpacing(6);

    m_lamp = new OnAirLamp(console);

    m_state = new QLabel(console);
    QFont stateFont = m_state->font();
    stateFont.setPointSizeF(stateFont.pointSizeF() * 1.25);
    stateFont.setBold(true);
    m_state->setFont(stateFont);

    m_toggle = new QPushButton(console);
    m_toggle->setCheckable(true);
    m_toggle->setCursor(Qt::PointingHandCursor);
    m_toggle->setMinimumWidth(150);
    m_toggle->setMinimumHeight(34);
    m_toggle->setStyleSheet(QStringLiteral(R"(
        QPushButton {
            border: 1px solid palette(mid);
            border-radius: 8px;
            padding: 4px 14px;
            font-weight: bold;
        }
        QPushButton:hover { border-color: )") + Theme::accent().name() + QStringLiteral(R"(; }
        QPushButton:checked {
            background: #27AE60;
            border-color: #58D68D;
            color: #FFFFFF;
        }
    )"));
    connect(m_toggle, &QPushButton::toggled, this, [this](bool on) {
        m_router->setEnabled(on);
    });

    // The value gets a label of its own rather than sitting inside the
    // explanatory text: the eye goes looking for the number, and it must
    // not drown in a sentence.
    m_volumeLabel = new QLabel(console);
    m_volumeLabel->setEnabled(false);

    m_volumeValue = new QLabel(console);
    QFont valueFont = m_volumeValue->font();
    valueFont.setBold(true);
    m_volumeValue->setFont(valueFont);
    m_volumeValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    auto *volumeHelp = helpButton(
        tr("This is a control of its own, not a meter of the system volume.\n\n"
           "The signal is taken from the application's output — that is, before "
           "the mixer's volume is applied to it. So neither the application's "
           "volume nor the speakers' affects the broadcast, and the level is set "
           "here."), console);

    // A broadcast control rather than a meter of the system volume: the
    // speakers' volume cannot be reproduced — the signal is taken before
    // the application's control.
    auto *level = new ClickableSlider(Qt::Horizontal, console);
    level->setRange(0, 150);
    level->setValue(m_router->level());
    connect(level, &QSlider::valueChanged, this, [this](int value) {
        m_router->setLevel(value);
        refreshState();
    });
    m_volumeBar = level;
    m_levelSlider = level;

    auto *reset = new QToolButton(console);
    reset->setText(QStringLiteral("⟲"));
    reset->setCursor(Qt::PointingHandCursor);
    reset->setToolTip(tr("Return the broadcast volume to %1 %")
                          .arg(BroadcastRouter::kDefaultLevel));
    connect(reset, &QToolButton::clicked, this, [this] {
        m_levelSlider->setValue(BroadcastRouter::kDefaultLevel);
    });
    m_resetButton = reset;

    m_meter = new LevelMeter(console);

    consoleLayout->addWidget(m_lamp,        0, 0);
    consoleLayout->addWidget(m_state,       0, 1);
    consoleLayout->addWidget(m_toggle,      0, 2, 2, 1, Qt::AlignRight | Qt::AlignVCenter);
    auto *volumeRow = new QWidget(console);
    auto *volumeRowLayout = new QHBoxLayout(volumeRow);
    volumeRowLayout->setContentsMargins(0, 0, 0, 0);
    volumeRowLayout->setSpacing(6);
    volumeRowLayout->addWidget(m_volumeLabel);
    volumeRowLayout->addWidget(volumeHelp);
    volumeRowLayout->addStretch(1);
    volumeRowLayout->addWidget(m_volumeValue);

    consoleLayout->addWidget(volumeRow, 1, 1);
    consoleLayout->addWidget(m_volumeBar,   2, 1);
    consoleLayout->addWidget(m_resetButton, 2, 2);
    consoleLayout->addWidget(m_meter,       3, 1, 1, 2);
    consoleLayout->setColumnStretch(1, 1);

    layout->addWidget(console);

    // --- the sources -------------------------------------------------------
    auto *caption = new QLabel(tr("Sources"), this);
    QFont captionFont = caption->font();
    captionFont.setBold(true);
    caption->setFont(captionFont);

    // The heading and the question mark on one line: the explanation is
    // needed once, but it would take up room in the list for ever.
    auto *captionRow = new QWidget(this);
    auto *captionLayout = new QHBoxLayout(captionRow);
    captionLayout->setContentsMargins(0, 0, 0, 0);
    captionLayout->setSpacing(6);
    captionLayout->addWidget(caption);
    captionLayout->addWidget(helpButton(
        tr("The switch on the right decides whether an application goes on the "
           "air. The whole row is clickable, not just the switch itself.\n\n"
           "New programs appear here switched off and stay quiet until you switch "
           "them on. That way nothing reaches the people you are talking to "
           "without your knowledge. The choice is remembered.\n\n"
           "Discord does not need switching on: the people on it would hear it as "
           "their own echo — their voice would come back to them through your "
           "microphone."), this));
    captionLayout->addStretch(1);
    layout->addWidget(captionRow);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    auto *container = new QWidget(scroll);
    m_appList = new QVBoxLayout(container);
    m_appList->setContentsMargins(0, 0, 0, 0);
    m_appList->setSpacing(4);
    m_appList->addStretch(1);
    scroll->setWidget(container);
    layout->addWidget(scroll, 1);

    m_empty = new QLabel(tr("Nothing is sounding yet — start a video or some music."), this);
    m_empty->setEnabled(false);
    m_empty->setAlignment(Qt::AlignCenter);
    layout->addWidget(m_empty);

    connect(m_router, &BroadcastRouter::appsChanged, this, &BroadcastPage::refreshApps);
    connect(m_router, &BroadcastRouter::enabledChanged, this, &BroadcastPage::refreshState);
    connect(m_router, &BroadcastRouter::levelChanged, this, [this](float peak) {
        static_cast<LevelMeter *>(m_meter)->push(peak);
    });

    refreshState();
    refreshApps();
}

void BroadcastPage::refreshState()
{
    const bool on = m_router->isEnabled();

    static_cast<OnAirLamp *>(m_lamp)->setLive(on);

    QSignalBlocker blocker(m_toggle);
    m_toggle->setChecked(on);
    m_toggle->setText(on ? tr("Stop") : tr("Go on air"));

    m_state->setText(on ? tr("On air") : tr("Not broadcasting"));

    m_volumeLabel->setText(tr("Broadcast volume"));
    m_volumeValue->setText(QStringLiteral("%1 %").arg(m_router->level()));
}

void BroadcastPage::refreshApps()
{
    const QList<AudioApp> apps = m_router->apps();
    m_empty->setVisible(apps.isEmpty());

    QSet<QString> present;

    for (const AudioApp &app : apps) {
        present.insert(app.key);

        SourceCard *card = m_cards.value(app.key);
        if (!card) {
            // A card is created once and lives for as long as the
            // application is sounding. Rebuilding the list on every poll
            // changed the widgets right under the cursor — clicks landed
            // in the wrong place or vanished.
            card = new SourceCard(app.key);
            connect(card, &SourceCard::toggled, this,
                    [this](const QString &key, bool onAir) {
                        m_router->setAllowed(key, onAir);
                    });
            m_cards.insert(app.key, card);
            m_appList->insertWidget(m_appList->count() - 1, card);
        }

        card->setLabel(app.label);
        card->setStreams(app.streams);
        card->setOnAir(app.allowed);
        card->setLive(app.live);
    }

    // Remove whatever has stopped sounding.
    for (auto it = m_cards.begin(); it != m_cards.end();) {
        if (present.contains(it.key())) {
            ++it;
            continue;
        }
        it.value()->deleteLater();
        it = m_cards.erase(it);
    }

    refreshState();
}

} // namespace sp
