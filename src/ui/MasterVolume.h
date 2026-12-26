#pragma once

#include <QWidget>

namespace sp {

class Button;
class Settings;
class Slider;

/// How loud everything Pipecast plays is, for the others and for oneself.
///
/// It stands at the foot of the sidebar, in sight on every page. It used to be
/// on the page of the relay, called "volume of the sounds" next to "volume of
/// the programs", and its owner looked for the overall volume and did not find
/// it.
///
/// One slider for both, because that is how one hears how loud it has come out
/// at the other end. The link divides it in two: the second line comes in above,
/// and the link and the line it belongs to stay where they are.
class MasterVolume : public QWidget {
    Q_OBJECT

public:
    explicit MasterVolume(Settings *settings, QWidget *parent = nullptr);

    bool isDivided() const;

Q_SIGNALS:
    void changed();

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void setVolume(bool theirs, int percent);
    void setDivided(bool on);
    void arrange();

    Settings *m_settings = nullptr;
    Slider   *m_theirs = nullptr;
    Slider   *m_mine = nullptr;
    Button   *m_link = nullptr;
    bool      m_updating = false;
};

} // namespace sp
