#pragma once

#include <QColor>
#include <QList>
#include <QPoint>
#include <QString>
#include <QWidget>

#include <functional>

class QLineEdit;

namespace sp {

struct Look;

/// Widgets of one size, as many in a line as fit.
class Flow : public QWidget {
public:
    explicit Flow(int gap, QWidget *parent = nullptr);
    void add(QWidget *cell);
    /// The next one begins a new line, if the window is wide enough for whole
    /// lines. Where it is not, they simply follow one another: broken twice, three
    /// lines used to become four, two of them nearly empty.
    void breakLine();

protected:
    void resizeEvent(QResizeEvent *event) override;

private:
    int m_gap;
    QList<QWidget *> m_cells;
    QList<qsizetype> m_breaks;
};

/// Any colour at all: the square of its shades, the strip of all hues, and its
/// number for whoever has one.
class ColourPicker : public QWidget {
    Q_OBJECT
public:
    explicit ColourPicker(const QColor &start, QWidget *parent = nullptr);
    QColor colour() const;

Q_SIGNALS:
    /// `finished`: the mouse has been let go, or the number entered.
    void changed(const QColor &colour, bool finished);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private:
    QRectF square() const;
    QRectF strip() const;
    void   follow(const QPointF &at);

    qreal      m_hue = 0;
    qreal      m_saturation = 1;
    qreal      m_value = 1;
    QLineEdit *m_number = nullptr;
    enum class Held { Nothing, Square, Strip } m_held = Held::Nothing;
};

/// A row of colours: the one that comes by itself, a handful that go with
/// everything, and at the end any other.
class ColourRow : public Flow {
    Q_OBJECT
public:
    /// `usual`: the look whose accent comes by itself. It is asked anew at every
    /// repaint: it follows the theme.
    ColourRow(const QString &name, const QString &usualName, const std::function<const Look &()> &usual,
              QWidget *parent = nullptr);

    /// An invalid colour is the one that comes by itself.
    void setChosen(const QColor &colour);
    QColor chosenColour() const { return m_chosen; }

    static const QList<QColor> &offered();

Q_SIGNALS:
    /// `finished`: false while it is still being dragged about.
    void chosen(const QColor &colour, bool finished);

private:
    class Dot;
    void openPicker();

    QColor       m_chosen;
    std::function<const Look &()> m_usual;
    QList<Dot *> m_dots;
};

} // namespace sp
