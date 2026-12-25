#include "ui/SearchField.h"

#include "ui/Icons.h"
#include "ui/Theme.h"

#include <QMouseEvent>
#include <QPainter>

namespace sp {

SearchField::SearchField(const QString &hint, QWidget *parent)
    : QLineEdit(parent)
{
    setPlaceholderText(hint);
    setAccessibleName(hint);
    setMouseTracking(true);
    setTextMargins(28, 0, 26, 0);
    setFixedHeight(40);
}

void SearchField::paintEvent(QPaintEvent *event)
{
    QLineEdit::paintEvent(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor ink = hasFocus() ? Theme::now().text : Theme::now().mute;
    Icons::paint(painter, Icon::Search, QRectF(11, 10, 20, 20), ink);
    if (!text().isEmpty()) {
        Icons::paint(painter, Icon::Close, QRectF(width() - 30, 11, 18, 18), Theme::now().mute);
    }
}

void SearchField::mousePressEvent(QMouseEvent *event)
{
    if (!text().isEmpty() && event->position().x() > width() - 36) {
        clear();
        return;
    }
    QLineEdit::mousePressEvent(event);
}

void SearchField::mouseMoveEvent(QMouseEvent *event)
{
    const bool cross = !text().isEmpty() && event->position().x() > width() - 36;
    setCursor(cross ? Qt::PointingHandCursor : Qt::IBeamCursor);
    QLineEdit::mouseMoveEvent(event);
}

} // namespace sp
