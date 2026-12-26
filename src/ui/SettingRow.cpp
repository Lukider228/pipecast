#include "ui/SettingRow.h"

#include "ui/Theme.h"

#include <QBoxLayout>
#include <QLabel>
#include <QPainter>

namespace sp {

QLabel *words(const QString &text, QWidget *parent, bool mute, int px)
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

SettingRow::SettingRow(const QString &title, const QString &note, const QList<QWidget *> &controls,
                       QWidget *parent, int least)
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

void SettingRow::setTitle(const QString &text) { m_title->setText(text); }

void SettingRow::setNote(const QString &text)
{
    m_note->setText(text);
    m_note->setVisible(!text.isEmpty());
}

QString SettingRow::title() const { return m_title->text(); }
QString SettingRow::note() const { return m_note->text(); }

void SettingRow::paintEvent(QPaintEvent *)
{
    QPainter(this).fillRect(QRect(0, height() - 1, width(), 1), Theme::now().line);
}

} // namespace sp
