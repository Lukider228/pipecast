#include "ui/MasterVolume.h"

#include "core/Settings.h"
#include "ui/Controls.h"
#include "ui/Theme.h"

#include <QPainter>
#include <QSignalBlocker>

#include <cmath>

namespace sp {
namespace {

constexpr int kCaption = 22;
constexpr int kLine = 26;
constexpr int kValue = 46;
constexpr int kStep = kCaption + kLine + 4; ///< from one volume to the next
constexpr int kEdge = 8;                    ///< in line with what stands above it

} // namespace

MasterVolume::MasterVolume(Settings *settings, QWidget *parent)
    : QWidget(parent)
    , m_settings(settings)
{
    // "Do not hear the sounds myself" used to be a switch of its own. It is the
    // same thing as one's own volume at nothing, and one control less.
    if (!m_settings->monitorEnabled()) {
        m_settings->setVolumesLinked(false);
        m_settings->setMonitorVolume(0);
        m_settings->setMonitorEnabled(true);
    }

    m_theirs = new Slider(0, 200, 100, tr("How loud the others hear the sounds"), this);
    m_mine = new Slider(0, 200, 100, tr("How loud you hear the sounds"), this);
    m_theirs->setValue(int(std::lround(m_settings->micVolume() * 100)));
    m_mine->setValue(int(std::lround(m_settings->monitorVolume() * 100)));
    connect(m_theirs, &QAbstractSlider::valueChanged, this, [this](int v) { setVolume(true, v); });
    connect(m_mine, &QAbstractSlider::valueChanged, this, [this](int v) { setVolume(false, v); });

    m_link = new Button(Icon::Link, QString(), this);
    m_link->setHeight(kCaption);
    connect(m_link, &QAbstractButton::clicked, this, [this] { setDivided(!isDivided()); });
    setDivided(isDivided());
}

bool MasterVolume::isDivided() const { return !m_settings->volumesLinked(); }

void MasterVolume::setDivided(bool on)
{
    m_settings->setVolumesLinked(!on);
    if (!on) {
        // Yours follows theirs: what the others hear is the reference.
        m_mine->setValue(m_theirs->value());
    }
    m_link->setIcon(on ? Icon::Unlink : Icon::Link);
    m_link->setToolTip(on ? tr("One volume for them and for you again")
                          : tr("Set it apart: for them and for yourself"));
    m_link->setAccessibleName(m_link->toolTip());
    m_mine->setVisible(on);
    setFixedHeight(on ? kStep + kCaption + kLine : kCaption + kLine);
    arrange();
}

void MasterVolume::setVolume(bool theirs, int percent)
{
    if (m_updating) {
        return;
    }
    m_updating = true;
    if (!isDivided()) {
        (theirs ? m_mine : m_theirs)->setValue(percent);
        m_settings->setMicVolume(float(percent) / 100);
        m_settings->setMonitorVolume(float(percent) / 100);
    } else if (theirs) {
        m_settings->setMicVolume(float(percent) / 100);
    } else {
        m_settings->setMonitorVolume(float(percent) / 100);
    }
    m_updating = false;
    update();
    Q_EMIT changed();
}

void MasterVolume::resizeEvent(QResizeEvent *) { arrange(); }

void MasterVolume::arrange()
{
    // In the lower line, which does not move: this stands at the foot of the
    // sidebar and grows upwards. In the upper one the link jumped from under the
    // mouse, and pressing it twice pressed something else.
    m_link->move(width() - m_link->sizeHint().width() - 3, isDivided() ? kStep : 0);
    m_link->resize(m_link->sizeHint());
    const int wide = width() - kEdge * 2 - kValue;
    m_theirs->setGeometry(kEdge, kCaption, wide, kLine);
    m_mine->setGeometry(kEdge, kStep + kCaption, wide, kLine);
    update();
}

void MasterVolume::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    const Look &l = Theme::now();
    QFont font = Theme::text(15);
    font.setFeature("tnum", 1);
    painter.setFont(font);
    const auto line = [&](int top, const QString &name, const Slider *slider) {
        painter.setPen(l.mute);
        painter.drawText(QRect(kEdge, top, width() - kEdge - 28, kCaption),
                         Qt::AlignLeft | Qt::AlignVCenter, name);
        painter.setPen(l.text);
        painter.drawText(QRect(width() - kEdge - kValue, top + kCaption, kValue, kLine),
                         Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("%1 %").arg(slider->value()));
    };
    line(0, isDivided() ? tr("They hear") : tr("Overall volume"), m_theirs);
    if (isDivided()) {
        line(kStep, tr("I hear"), m_mine);
    }
}

} // namespace sp
