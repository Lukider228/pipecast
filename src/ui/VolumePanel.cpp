#include "ui/VolumePanel.h"

#include <QCheckBox>
#include <QGridLayout>
#include <QIcon>
#include <QLabel>
#include "ui/ClickableSlider.h"

#include <QSlider>
#include <QToolButton>

namespace sp {
namespace {

/// Ползунки в процентах, 0…200. Выше 100 % — усиление тихих записей.
constexpr int kMaxPercent = 200;

int toPercent(float value) { return int(value * 100.0f + 0.5f); }
float fromPercent(int percent) { return float(percent) / 100.0f; }

} // namespace

VolumePanel::VolumePanel(QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QGridLayout(this);
    // Боковых отступов нет: панель вложена в строку, у которой они уже
    // есть, и вдвоём они отодвигали кнопки от края заметно дальше, чем
    // всё остальное в окне.
    layout->setContentsMargins(0, 2, 0, 2);
    layout->setVerticalSpacing(2);

    // --- микрофон ----------------------------------------------------------
    auto *micTitle = new QLabel(tr("Собеседнику"), this);
    micTitle->setToolTip(tr("Громкость звуков в виртуальном микрофоне — "
                            "то, что слышат в Discord или в игре."));

    m_micSlider = new ClickableSlider(Qt::Horizontal, this);
    m_micSlider->setRange(0, kMaxPercent);
    m_micSlider->setValue(100);
    m_micSlider->setToolTip(micTitle->toolTip());

    m_micLabel = new QLabel(this);
    m_micLabel->setMinimumWidth(48);
    m_micLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    // --- связка ------------------------------------------------------------
    m_linkButton = new QToolButton(this);
    m_linkButton->setCheckable(true);
    m_linkButton->setChecked(true);
    m_linkButton->setAutoRaise(true);
    m_linkButton->setIcon(QIcon::fromTheme(QStringLiteral("link")));
    m_linkButton->setText(QStringLiteral("⛓"));
    m_linkButton->setToolTip(tr("Связать громкости.\n\n"
                                "Пока связка включена, ты слышишь ровно то же, "
                                "что и собеседник, и не приходится гадать, "
                                "насколько громко получилось."));

    // --- наушники ----------------------------------------------------------
    m_monitorToggle = new QCheckBox(tr("Себе"), this);
    m_monitorToggle->setChecked(true);
    m_monitorToggle->setToolTip(tr("Проигрывать звук себе в наушники. "
                                   "Выключи, если не хочешь слышать то, "
                                   "что отправляешь."));

    m_monitorSlider = new ClickableSlider(Qt::Horizontal, this);
    m_monitorSlider->setRange(0, kMaxPercent);
    m_monitorSlider->setValue(100);

    m_monitorLabel = new QLabel(this);
    m_monitorLabel->setMinimumWidth(48);
    m_monitorLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);

    // --- ядерная кнопка ----------------------------------------------------
    m_nuclearButton = new QToolButton(this);
    m_nuclearButton->setCheckable(true);
    m_nuclearButton->setText(QStringLiteral("☢"));
    m_nuclearButton->setObjectName(QStringLiteral("nuclearButton"));
    m_nuclearButton->setCursor(Qt::PointingHandCursor);
    m_nuclearButton->setToolTip(tr(
        "Красная кнопка\n\n"
        "Множит громкость в %1 раз. Всё, что не влезает, срезается "
        "ограничителем — получается не «громче», а грязный перегруз.")
        .arg(int(kNuclearGain)));

    connect(m_nuclearButton, &QToolButton::toggled, this, [this](bool on) {
        applyNuclearLook(on);
        updateLabels();
        Q_EMIT nuclearChanged(on);
    });

    layout->addWidget(micTitle,        0, 0);
    layout->addWidget(m_micSlider,     0, 1);
    layout->addWidget(m_micLabel,      0, 2);
    layout->addWidget(m_linkButton,    0, 3, 2, 1);
    layout->addWidget(m_nuclearButton, 0, 4, 2, 1);
    layout->addWidget(m_monitorToggle, 1, 0);
    layout->addWidget(m_monitorSlider, 1, 1);
    layout->addWidget(m_monitorLabel,  1, 2);
    layout->setColumnStretch(1, 1);

    connect(m_micSlider, &QSlider::valueChanged, this, [this](int value) {
        if (m_updating) {
            return;
        }
        m_updating = true;
        if (isLinked()) {
            m_monitorSlider->setValue(value);
            Q_EMIT monitorVolumeChanged(fromPercent(value));
        }
        m_updating = false;
        updateLabels();
        Q_EMIT micVolumeChanged(fromPercent(value));
    });

    connect(m_monitorSlider, &QSlider::valueChanged, this, [this](int value) {
        if (m_updating) {
            return;
        }
        m_updating = true;
        if (isLinked()) {
            m_micSlider->setValue(value);
            Q_EMIT micVolumeChanged(fromPercent(value));
        }
        m_updating = false;
        updateLabels();
        Q_EMIT monitorVolumeChanged(fromPercent(value));
    });

    connect(m_linkButton, &QToolButton::toggled, this, [this](bool linked) {
        if (linked && m_monitorSlider->value() != m_micSlider->value()) {
            // При включении связки подтягиваем «себе» к тому, что уходит
            // собеседнику: ориентир всегда эфирная громкость.
            m_monitorSlider->setValue(m_micSlider->value());
        }
        updateLabels();
        Q_EMIT linkedChanged(linked);
    });

    connect(m_monitorToggle, &QCheckBox::toggled, this, [this](bool enabled) {
        m_monitorSlider->setEnabled(enabled);
        updateLabels();
        Q_EMIT monitorEnabledChanged(enabled);
    });

    updateLabels();
}

void VolumePanel::applyNuclearLook(bool on)
{
    // Пока режим включён, ползунки красные. Цифры рядом с ними в этот
    // момент показывают шестикратные значения, и без явного сигнала
    // легко решить, что это обычная громкость.
    const QString nuclearStyle = QStringLiteral(R"(
        QSlider::sub-page:horizontal { background: #C0392B; }
        QSlider::handle:horizontal   { background: #E74C3C; }
        QSlider::handle:horizontal:hover { background: #FF6B6B; }
    )");

    const QString style = on ? nuclearStyle : QString();
    m_micSlider->setStyleSheet(style);
    m_monitorSlider->setStyleSheet(style);

    QPalette labelPalette = palette();
    if (on) {
        labelPalette.setColor(QPalette::WindowText, QColor(0xE7, 0x4C, 0x3C));
    }
    m_micLabel->setPalette(labelPalette);
    m_monitorLabel->setPalette(labelPalette);
}

void VolumePanel::updateLabels()
{
    const bool nuclear = m_nuclearButton && m_nuclearButton->isChecked();
    const int multiplier = nuclear ? int(kNuclearGain) : 1;

    m_micLabel->setText(QStringLiteral("%1 %").arg(m_micSlider->value() * multiplier));

    if (m_monitorToggle->isChecked()) {
        m_monitorLabel->setText(
            QStringLiteral("%1 %").arg(m_monitorSlider->value() * multiplier));
    } else {
        m_monitorLabel->setText(tr("выкл"));
    }
}

bool VolumePanel::isNuclear() const
{
    return m_nuclearButton && m_nuclearButton->isChecked();
}

void VolumePanel::setNuclear(bool on)
{
    if (m_nuclearButton) {
        m_nuclearButton->setChecked(on);
        applyNuclearLook(on);
    }
}

float VolumePanel::micVolume() const { return fromPercent(m_micSlider->value()); }
float VolumePanel::monitorVolume() const { return fromPercent(m_monitorSlider->value()); }
bool VolumePanel::isLinked() const { return m_linkButton->isChecked(); }
bool VolumePanel::isMonitorEnabled() const { return m_monitorToggle->isChecked(); }

void VolumePanel::setMicVolume(float value)
{
    m_updating = true;
    m_micSlider->setValue(toPercent(value));
    m_updating = false;
    updateLabels();
}

void VolumePanel::setMonitorVolume(float value)
{
    m_updating = true;
    m_monitorSlider->setValue(toPercent(value));
    m_updating = false;
    updateLabels();
}

void VolumePanel::setLinked(bool linked)
{
    m_linkButton->setChecked(linked);
}

void VolumePanel::setMonitorEnabled(bool enabled)
{
    m_monitorToggle->setChecked(enabled);
    m_monitorSlider->setEnabled(enabled);
    updateLabels();
}

} // namespace sp
