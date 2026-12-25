#pragma once

#include <QHash>
#include <QList>
#include <QScrollArea>
#include <QString>

class QPropertyAnimation;

#include <functional>

namespace sp {

class SoundTile;

/// The data of one tile. The grid knows nothing about the library — it is
/// handed a ready-made list, and answers for the layout, the dragging and
/// the look.
struct GridItem {
    QString path;
    QString title;
    QString duration;
    bool    hasCue = false;
    int     gainPercent = 100;
    /// The assigned key, "Num 6" for example. Empty means none.
    QString shortcut;
    /// The sound's own picture. Empty means the first letter is drawn.
    QString imagePath;
};

/// A grid of sounds with a layout and dragging of its own.
///
/// Written instead of using QListView deliberately. In icon mode that one
/// can neither drag a tile along with the cursor, nor part to make room
/// for it, nor move its neighbours smoothly — which is where "no idea
/// where it moved to" and the eternal extra column at the right edge came
/// from.
///
/// Here all of it is ours: positions are computed by hand, every tile is a
/// widget of its own, and rearrangements are animated like dragging icons
/// on a phone.
class SoundGrid : public QScrollArea {
    Q_OBJECT

public:
    /// The minimum width of a tile. There will be as many columns as fit
    /// at that width, and the leftover pixels are shared out equally among
    /// them — which is why the grid always fills the whole width with
    /// nothing left over.
    /// The tile style.
    ///
    /// Rows are what we started with: the name across the full width,
    /// markers on the right. Good when there are many sounds and they are
    /// told apart by name.
    ///
    /// Squares are like the pads on things such as Voicemod: large buttons
    /// with a picture. Good when there are a couple of dozen sounds and
    /// they are recognised by sight.
    enum class Style { Rows, Squares };

    void setStyle(Style style);
    Style style() const { return m_style; }

    static constexpr int kGap = 8;

    /// The sizes depend on the style, so these are methods rather than
    /// constants.
    int minTileWidth() const { return m_style == Style::Squares ? 104 : 190; }
    int tileHeight()   const { return m_style == Style::Squares ? 112 : 44; }

    explicit SoundGrid(QWidget *parent = nullptr);

    void setItems(const QList<GridItem> &items);

    /// Update the key shown on one tile without rebuilding the grid.
    /// A rebuild moves tiles under the cursor and eats clicks.
    void updateShortcut(const QString &path, const QString &text);
    /// Change one tile's picture without rebuilding the grid.
    void updateImage(const QString &path, const QString &imagePath);

    /// The order of the paths as they lie right now.
    QStringList order() const;

    /// Update one tile's length without moving anything about.
    ///
    /// Rebuilding the grid for the sake of one number moved tiles under
    /// the cursor: the duration becomes known an instant after the first
    /// press, and the next click landed on a tile that had already
    /// shifted.
    void updateDuration(const QString &path, const QString &duration);
    void updateGain(const QString &path, int percent);

    void setPlayingPath(const QString &path);
    void setSelectedPath(const QString &path);
    QString selectedPath() const { return m_selected; }

    /// In editing mode tiles are dragged and renamed rather than
    /// played.
    void setEditMode(bool on);
    bool isEditMode() const { return m_editMode; }

    /// A tile was let go outside the grid. Returns whether somebody took it
    /// there; if not, it goes back into its place like after any other drag.
    std::function<bool(const QString &path, const QPoint &globalPos)> onDroppedOutside;

    /// The files of these sounds were moved: what is selected and what is
    /// playing are still the same sounds.
    void followMoves(const QHash<QString, QString> &moved);

Q_SIGNALS:
    /// A double click (or a single one on the play button in normal mode).
    void activated(const QString &path);
    void selectionChanged(const QString &path);
    void renameRequested(const QString &path);
    /// Right click outside editing mode: listen through the headphones
    /// only.
    void previewRequested(const QString &path);
    /// The wheel over a tile: change its own volume.
    void gainStepRequested(const QString &path, int step);
    void moveToCategoryRequested(const QString &path);
    /// "Hotkey…" in the tile menu: bind a key to this sound.
    void shortcutRequested(const QString &path);
    /// "Picture…" in the tile menu.
    void imageRequested(const QString &path);
    /// "Remove picture" in the tile menu; only offered when there is one.
    void imageRemoveRequested(const QString &path);
    /// A tile is being dragged and the cursor is here, in global
    /// coordinates. It may well be outside the grid.
    void dragMoved(const QPoint &globalPos);
    /// The user finished dragging and the order changed.
    void orderChanged(const QStringList &paths);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    int columnCount() const;
    int tileWidth() const;
    QPoint slotPosition(int index) const;
    /// The index of the cell a point inside the canvas falls into.
    int slotAt(const QPoint &point) const;

    void relayout(bool animated);
    void updateCanvasHeight();

    void beginDrag(SoundTile *tile, const QPoint &grabOffset);
    void updateDrag(const QPoint &canvasPos);
    void endDrag(const QPoint &globalPos);

    QWidget          *m_canvas = nullptr;
    Style m_style = Style::Rows;
    QList<SoundTile *> m_tiles;
    QHash<SoundTile *, QPropertyAnimation *> m_animations;

    QString m_selected;
    QString m_playing;
    bool    m_editMode = false;

    // --- dragging state ----------------------------------------------------
    SoundTile *m_dragTile   = nullptr;
    QPoint     m_grabOffset;
    QPoint     m_pressPoint;
    SoundTile *m_pressTile  = nullptr;
    int        m_dragIndex  = -1;
    bool       m_orderDirty = false;
};

} // namespace sp
