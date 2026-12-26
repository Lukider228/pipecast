#include "ui/PageStack.h"

#include "ui/Motion.h"

#include <QPainter>
#include <QVariantAnimation>

namespace sp {

QPixmap pictureOf(const QWidget *widget)
{
    QWidget *window = widget->window();
    return window->grab(QRect(widget->mapTo(window, QPoint(0, 0)), widget->size()));
}

Dissolve::Dissolve(QWidget *over)
    : QWidget(over)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    if (over->isVisible() && Motion::speed() > 0) {
        m_picture = pictureOf(over);
    }
    setGeometry(over->rect());
}

void Dissolve::start(int durationMs)
{
    // One at a time: the one before is in this picture as far as it has come.
    for (QWidget *child : parentWidget()->findChildren<QWidget *>(Qt::FindDirectChildrenOnly)) {
        if (auto *before = dynamic_cast<Dissolve *>(child); before && before != this) {
            before->hide();
            before->deleteLater();
        }
    }
    if (m_picture.isNull()) {
        deleteLater();
        return;
    }
    raise();
    QWidget::show();
    auto *animation = new QVariantAnimation(this);
    animation->setDuration(int(durationMs * Motion::speed()));
    animation->setStartValue(1.0);
    animation->setEndValue(0.0);
    animation->setEasingCurve(QEasingCurve::OutCubic);
    connect(animation, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_opacity = value.toReal();
        update();
    });
    connect(animation, &QVariantAnimation::finished, this, &QObject::deleteLater);
    animation->start();
}

void Dissolve::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setOpacity(m_opacity);
    painter.drawPixmap(0, 0, m_picture);
}

// ---------------------------------------------------------------------------

PageStack::PageStack(QWidget *parent)
    : QWidget(parent)
{
}

void PageStack::addPage(QWidget *page)
{
    page->setParent(this);
    page->setVisible(m_pages.isEmpty());
    if (m_pages.isEmpty()) {
        m_current = page;
    }
    m_pages.append(page);
}

void PageStack::show(QWidget *page)
{
    if (page == m_current) {
        return;
    }
    auto *old = new Dissolve(this);
    if (m_current) {
        m_current->hide();
    }
    m_current = page;
    page->setGeometry(rect());
    page->show();
    old->start(170);
}

void PageStack::resizeEvent(QResizeEvent *)
{
    for (QWidget *page : std::as_const(m_pages)) {
        page->setGeometry(rect());
    }
}

} // namespace sp
