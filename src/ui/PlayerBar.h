#pragma once

#include "ui/Controls.h"

#include <QWidget>

class QLineEdit;

namespace sp {

class Equalizer;

/// The row under the timeline: what is in the timeline, and everything one
/// does to it while it plays.
///
/// Stop is always here, always in the same corner and always the largest thing
/// in the row: it is the one button that is pressed in a hurry.
class PlayerBar : public QWidget {
    Q_OBJECT

public:
    explicit PlayerBar(QWidget *parent = nullptr);

    enum class Source { Nothing, Library, Catalog, Phrase };

    struct Shown {
        Source  source = Source::Nothing;
        QString name;
        qint64  durationMs = 0;
        qint64  positionMs = -1; ///< negative: not playing
        bool    paused = false;
        bool    onlyMe = false;
        int     gainPercent = 100;
        /// What the "add" button of a catalog sound can do.
        enum class Adding { Can, Coming, Done } adding = Adding::Can;
    };
    /// One of the things that are sounding, however many times over.
    struct Sounding {
        QString path;
        QString title;
        int     copies = 1;
        bool    onlyMe = false;
        bool operator==(const Sounding &) const = default;
    };
    /// Everything that is sounding. Shown where there is room for it and as soon
    /// as there is more than the one in the bar: with sounds on top of each
    /// other one has to see which they are and be able to stop one of them.
    void setSounding(const QList<Sounding> &all);

    /// Cheap to call at every frame: only what has changed is repainted.
    void present(const Shown &shown);
    const Shown &shown() const { return m_shown; }

    void setLoop(bool on);
    void setBoost(bool on);
    /// The panel beside the sounds shows the volume and all the rest.
    void setPanelShown(bool on);
    void setStopKey(const QString &key);
    void setAddText(const QString &text);
    /// Whether the volume of the sound is here to be seen; a narrow window has
    /// no room for it, and then it is in the menu.
    bool showsVolume() const { return m_gainLeft > 0; }
    /// What is sounding, by pitch, in the middle of a wide window. Whoever knows
    /// the sound has to feed it.
    Equalizer *lamps() const { return m_lamps; }
    /// Where the overdrive is, for what comes out of it.
    QPoint boostCentre() const { return m_boost->geometry().center(); }
    /// Edit the name right where it stands.
    void beginRename();

Q_SIGNALS:
    void stopRequested();
    void playPauseRequested();
    void loopToggled(bool on);
    void boostToggled(bool on);
    void gainChanged(int percent);
    void menuRequested(const QPoint &globalPos);
    void renamed(const QString &name);
    void addRequested();
    void voiceChosen(const QString &path);
    void voiceStopRequested(const QString &path);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    class StopButton;
    class Voices;

    void   arrange();
    void   refreshAdd();
    void   endRename(bool keep);
    QRect  nameRect() const;
    QString timeText() const;

    Shown       m_shown;
    QString     m_time;
    StopButton *m_stop = nullptr;
    Button     *m_play = nullptr;
    Button     *m_loop = nullptr;
    Slider     *m_gain = nullptr;
    Button     *m_boost = nullptr;
    Button     *m_menu = nullptr;
    Button     *m_add = nullptr;
    QLineEdit  *m_edit = nullptr;
    Voices     *m_voices = nullptr;
    Equalizer  *m_lamps = nullptr;
    bool        m_panelShown = false;
    int         m_nameRight = 0;
    int         m_gainLeft = 0;
    QString     m_addText;
    Motion      m_live{this, 160};
};

} // namespace sp
