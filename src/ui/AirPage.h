#pragma once

#include <QHash>
#include <QWidget>

class QVBoxLayout;

namespace sp {

class BroadcastRouter;
class Button;
class Label;
class Slider;
class SourceRow;

/// Which programs the others hear besides one's voice.
///
/// One switch per program and nothing above it: on means they hear it, now.
/// The page used to have a button to go on the air as well, a strip that was
/// empty most of the time, and the volume of the soundboard, which has nothing
/// to do with programs. Its owner asked what all of it was.
class AirPage : public QWidget {
    Q_OBJECT

public:
    explicit AirPage(BroadcastRouter *router, QWidget *parent = nullptr);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    void refresh();

    BroadcastRouter *m_router = nullptr;

    Label       *m_note = nullptr;
    Button      *m_stop = nullptr;
    QVBoxLayout *m_list = nullptr;
    Label       *m_empty = nullptr;
    QHash<QString, SourceRow *> m_rows;
    Slider      *m_level = nullptr;
    Label       *m_levelText = nullptr;
};

} // namespace sp
