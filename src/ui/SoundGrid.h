#pragma once

#include "playback/Player.h"
#include "ui/SoundTile.h"

#include <QHash>
#include <QList>
#include <QScrollArea>

#include <functional>

class QPropertyAnimation;

namespace sp {

class Button;

/// The sounds of the open category.
///
/// One press shows a sound in the timeline; two start it. A press that starts
/// things at once would be quicker, but then there would be no way to look at
/// a sound without everybody hearing it.
class SoundGrid : public QScrollArea {
    Q_OBJECT

public:
    enum class Style { Tiles, Rows };

    explicit SoundGrid(WaveCache *waves, QWidget *parent = nullptr);

    /// `fresh` means another category has been opened, as opposed to a change
    /// in this one: its tiles come in instead of simply being there.
    void setItems(const QList<GridItem> &items, bool fresh = false);
    void setStyle(Style style);
    Style style() const { return m_style; }

    /// Whether tiles can change places. Search results cannot: there is no
    /// order of theirs to remember.
    void setCanReorder(bool can) { m_canReorder = can; }

    /// A last entry of another kind, after the sounds. Empty takes it away.
    void setFooter(const QString &text);
    /// What to say when there is nothing to show.
    void setEmptyText(const QString &text);

    QString selectedPath() const { return m_selected; }
    void setSelectedPath(const QString &path);
    void showVoices(const QList<Player::Voice> &voices);

    void updateKey(const QString &path, const QString &key);
    void updateDuration(const QString &path, qint64 ms);
    void updateImage(const QString &path, const QString &imagePath);
    void followMoves(const QHash<QString, QString> &moved);

    SoundTile *tileFor(const QString &path) const;
    QStringList order() const;
    int count() const { return int(m_tiles.size()); }
    QString firstPath() const { return m_tiles.isEmpty() ? QString() : m_tiles.first()->path(); }

    /// Step the selection with the arrows. False if the key is not one.
    bool stepSelection(int key);

    /// A tile has been let go of outside the grid. Returns true if somebody
    /// took it.
    std::function<bool(const QString &path, const QPoint &globalPos)> onDroppedOutside;

Q_SIGNALS:
    void selectionChanged(const QString &path);
    void activated(const QString &path);
    void listenRequested(const QString &path);
    void menuRequested(const QString &path, const QPoint &globalPos);
    void gainStepRequested(const QString &path, int step);
    void orderChanged(const QStringList &paths);
    /// A tile is being carried; where the mouse is.
    void dragMoved(const QPoint &globalPos);
    void footerClicked();

protected:
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    static constexpr int kGap = 10;
    static constexpr int kSide = 16;

    int    columnCount() const;
    int    tileWidth() const;
    int    tileHeight() const { return m_style == Style::Rows ? SoundTile::kRowHeight : SoundTile::kTileHeight; }
    int    rowGap() const { return m_style == Style::Rows ? 4 : kGap; }
    QPoint slotPosition(int index) const;
    int    slotAt(const QPoint &point) const;
    void   relayout(bool animated);
    /// How wide the names are, for the rows.
    void   measureNames();
    int    nameWidth() const;
    void   slideTo(SoundTile *tile, const QPoint &target);

    void beginDrag(SoundTile *tile, const QPoint &grabOffset);
    void updateDrag(const QPoint &canvasPos);
    void endDrag(const QPoint &globalPos);
    /// Put back whatever is in the hand; the list under it has changed.
    void cancelDrag();

    WaveCache          *m_waves = nullptr;
    QWidget            *m_canvas = nullptr;
    QList<SoundTile *>  m_tiles;
    Button             *m_footer = nullptr;
    QString             m_emptyText;
    QHash<SoundTile *, QPropertyAnimation *> m_animations;

    Style   m_style = Style::Tiles;
    int     m_usualName = 200;   ///< most of them fit into this
    int     m_longestName = 200;
    bool    m_canReorder = true;
    QString m_selected;

    SoundTile *m_pressTile = nullptr;
    QPoint     m_pressPoint;
    SoundTile *m_dragTile = nullptr;
    QPoint     m_grabOffset;
    int        m_dragIndex = -1;
    bool       m_orderDirty = false;
};

} // namespace sp
