#pragma once

#include "audio/WaveCache.h"
#include "ui/Motion.h"

#include <QPixmap>
#include <QString>
#include <QWidget>

#include <vector>

namespace sp {

/// What the grid needs to know about a sound to draw it.
struct GridItem {
    QString path;
    QString title;
    qint64  durationMs = 0;
    QString key;       ///< "Num 3", empty if none
    QString imagePath;
    /// The mark of its category, where sounds of several stand side by side. Among
    /// their own kind they do without: -1.
    int     hue = -1;
};

/// One sound.
///
/// A real widget rather than something drawn by a delegate: only that way can
/// a tile be lifted above the rest, dragged along with the cursor and have its
/// position animated.
class SoundTile : public QWidget {
    Q_OBJECT

public:
    explicit SoundTile(QWidget *parent = nullptr);

    static constexpr int kTileHeight = 86;
    static constexpr int kRowHeight  = 42;

    void setItem(const GridItem &item);
    /// By value: tiles are reused, and a reference held through a dialog or a
    /// rescan would turn into the path of another sound.
    QString path() const { return m_item.path; }
    QString title() const { return m_item.title; }
    QString key() const { return m_item.key; }
    bool    hasImage() const { return !m_item.imagePath.isEmpty(); }
    /// The room the mark of the category takes before the name.
    int  markWidth() const { return m_item.hue < 0 ? 0 : 17; }

    void setKey(const QString &key);
    void setDuration(qint64 ms);
    void setImage(const QString &path);
    void setWave(const WaveThumbPtr &wave);

    /// A row across the whole width instead of a tile.
    void setRow(bool row);
    /// How much of a row the names take. The grid knows: all the waves begin on
    /// one line, right after the names, and not in the middle of the screen.
    void setNameWidth(int px);
    void setSelected(bool on);
    bool isSelected() const { return m_selected; }
    void setDragging(bool on);

    enum class Playing { No, ForAll, ForMe };
    void setPlaying(Playing playing, qreal progress);
    Playing playing() const { return m_playing; }
    /// How many times it is sounding at once, one on top of another.
    void setCopies(int copies);
    int  copies() const { return m_copies; }
    /// It has been started from this point: the light spreads out of it. One that
    /// is lit already answers with a ring, or in overlap mode nothing would be
    /// seen of the second press.
    void strike(const QPoint &from);
    /// Its key has been pressed, perhaps in the middle of a game: the cap on the
    /// tile goes down with it, and the light comes from there.
    void strikeKey();
    /// The theme has changed, and the wave may have to be drawn otherwise.
    void refreshWave() { rebuildBars(); }

    /// The width of everything in a row but the name and the wave.
    static constexpr int kRowRest = 150;

    /// What the mouse would press at this point.
    enum class Tool { None, Listen, Menu };
    Tool toolAt(const QPoint &point) const;
    /// Where the button is, for whoever has to press it.
    QPoint toolCentre(Tool tool) const { return toolRect(tool).center(); }

    /// Come into view after so many milliseconds.
    void appear(int delayMs);

protected:
    void paintEvent(QPaintEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    QRect  waveRect() const;
    QRect  toolRect(Tool tool) const;
    QRect  capRect() const;
    qreal  reachFrom(const QPointF &point) const;
    int    barCount() const;
    void   rebuildBars();
    void   paintWave(QPainter &painter, const QColor &done, const QColor &left);
    int    paintMark(QPainter &painter, int left, int middle, const QColor &onLamp, qreal lit);
    void   paintTime(QPainter &painter, const QRect &where, const QColor &ink, const QColor &lamp);
    void   paintCap(QPainter &painter, const QString &key, const QColor &ink);
    void   fetchPicture();

    GridItem     m_item;
    WaveThumbPtr m_wave;
    std::vector<float> m_bars;
    QPixmap      m_picture; ///< cut to size; null while there is none
    bool         m_row = false;
    int          m_nameWidth = 200;
    int          m_copies = 0;
    bool         m_selected = false;
    bool         m_dragging = false;
    Playing      m_playing = Playing::No;
    /// The colour it lights up in; kept while it fades out again.
    Playing      m_lastPlaying = Playing::ForAll;
    qreal        m_progress = 0;
    Tool         m_overTool = Tool::None;

    Motion m_hover{this};
    Motion m_light{this, 150};
    Motion m_ripple{this, 460};
    Motion m_cap{this, 240};
    QPointF m_origin;
    Motion m_ring{this, 120};
    Motion m_lift{this, 120};
    Motion m_grow{this, 260};
    Motion m_appear{this, 170};
    Motion m_pictureIn{this, 220};
};

} // namespace sp
