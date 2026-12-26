#pragma once

#include <QPixmap>
#include <QWidget>

namespace sp {

/// What is on the screen where this widget is, with everything behind it. A
/// widget asked for its own picture leaves out the ground it stands on and puts
/// another colour in its place: at every change of a page in the settings a
/// darker rectangle flashed up.
QPixmap pictureOf(const QWidget *widget);

/// The previous picture of a widget, dissolving over the new one.
///
/// Fading a live widget in would mean drawing all of it through a buffer at
/// every frame. A picture of what was there costs one copy and looks the same.
class Dissolve : public QWidget {
public:
    /// Take the picture now, change whatever is to be changed, then call
    /// start().
    explicit Dissolve(QWidget *over);
    void start(int durationMs);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QPixmap m_picture;
    qreal   m_opacity = 1;
};

/// The pages of the window, one at a time.
class PageStack : public QWidget {
public:
    explicit PageStack(QWidget *parent = nullptr);
    void addPage(QWidget *page);
    void show(QWidget *page);
    QWidget *current() const { return m_current; }

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    QList<QWidget *> m_pages;
    QWidget *m_current = nullptr;
};

} // namespace sp
