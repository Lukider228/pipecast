#pragma once

#include <QHash>
#include <QWidget>

class QLabel;
class QScrollArea;
class QVBoxLayout;

namespace sp {

class BroadcastRouter;
class Button;
class Equalizer;
class Label;
class Slider;
class SourceRow;

/// Which programs the others hear besides one's voice.
///
/// One switch per program and nothing above it: on means they hear it, now.
/// The page used to have a button to go on the air as well, a strip that was
/// empty most of the time, and the volume of the soundboard, which has nothing
/// to do with programs. Its owner asked what all of it was.
///
/// What goes out is seen on the equaliser: under the list in an ordinary
/// window, beside it in a wide one, where the switches would otherwise stand a
/// whole screen away from the names they belong to.
class AirPage : public QWidget {
    Q_OBJECT

public:
    explicit AirPage(BroadcastRouter *router, QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void refresh();
    void arrange();

    BroadcastRouter *m_router = nullptr;

    Label       *m_title = nullptr;
    Label       *m_note = nullptr;
    Button      *m_stop = nullptr;
    QScrollArea *m_scroll = nullptr;
    QVBoxLayout *m_list = nullptr;
    QLabel      *m_empty = nullptr;
    QHash<QString, SourceRow *> m_rows;
    Equalizer   *m_equalizer = nullptr;
    Label       *m_caption = nullptr;
    Slider      *m_level = nullptr;
    Label       *m_levelText = nullptr;
    QLabel      *m_about = nullptr;
    int          m_line = 0; ///< above the volume
    float        m_loud = 0; ///< how far the stripe in the slider reaches
    int          m_column = 0;
};

} // namespace sp
