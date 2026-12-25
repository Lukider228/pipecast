#pragma once

#include <QPixmap>
#include <QWidget>

namespace sp {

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
