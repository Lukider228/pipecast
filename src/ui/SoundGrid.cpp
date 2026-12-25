#include "ui/SoundGrid.h"

#include "ui/SoundTile.h"

#include <QApplication>
#include <QMenu>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QPropertyAnimation>
#include <QResizeEvent>
#include <QScrollBar>

#include <algorithm>

namespace sp {
namespace {

/// How long a tile takes to travel to a new place. Long enough for the
/// eye to follow the movement, and short enough not to be a wait.
constexpr int kMoveDurationMs = 180;

} // namespace

void SoundGrid::setStyle(Style style)
{
    if (m_style == style) {
        return;
    }
    m_style = style;

    for (SoundTile *tile : m_tiles) {
        tile->setSquare(style == Style::Squares);
    }
    relayout(false);
}

SoundGrid::SoundGrid(QWidget *parent)
    : QScrollArea(parent)
{
    setFrameShape(QFrame::NoFrame);
    setWidgetResizable(false);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    m_canvas = new QWidget(this);
    m_canvas->setAutoFillBackground(false);
    setWidget(m_canvas);

    m_canvas->installEventFilter(this);
    m_canvas->setMouseTracking(true);
}

// ---------------------------------------------------------------------------
// Geometry
// ---------------------------------------------------------------------------

int SoundGrid::columnCount() const
{
    const int width = viewport()->width();
    return std::max(1, (width - kGap) / (minTileWidth() + kGap));
}

int SoundGrid::tileWidth() const
{
    const int columns = columnCount();
    // The remainder of the division is shared out among the columns, so
    // the grid takes the full width with no empty strip at the right
    // edge.
    return (viewport()->width() - kGap * (columns + 1)) / columns;
}

QPoint SoundGrid::slotPosition(int index) const
{
    const int columns = columnCount();
    const int column = index % columns;
    const int row = index / columns;
    return {kGap + column * (tileWidth() + kGap),
            kGap + row * (tileHeight() + kGap)};
}

int SoundGrid::slotAt(const QPoint &point) const
{
    const int columns = columnCount();
    const int column = std::clamp((point.x() - kGap) / (tileWidth() + kGap), 0, columns - 1);
    const int row = std::max(0, (point.y() - kGap) / (tileHeight() + kGap));

    return std::clamp(row * columns + column, 0, int(m_tiles.size()) - 1);
}

void SoundGrid::updateCanvasHeight()
{
    const int columns = columnCount();
    const int rows = (int(m_tiles.size()) + columns - 1) / columns;
    const int height = kGap + rows * (tileHeight() + kGap);
    m_canvas->resize(viewport()->width(), std::max(height, viewport()->height()));
}

void SoundGrid::relayout(bool animated)
{
    updateCanvasHeight();

    const int width = tileWidth();

    for (int i = 0; i < m_tiles.size(); ++i) {
        SoundTile *tile = m_tiles.at(i);
        if (tile == m_dragTile) {
            continue; // this one travels with the cursor
        }

        const QPoint target = slotPosition(i);
        tile->resize(width, tileHeight());

        if (!animated || !tile->isVisible()) {
            tile->move(target);
            continue;
        }
        if (tile->pos() == target) {
            continue;
        }

        // The neighbours part smoothly — that is exactly what makes the
        // rearrangement legible: you can see who went where.
        QPropertyAnimation *&animation = m_animations[tile];
        if (!animation) {
            animation = new QPropertyAnimation(tile, "pos", this);
            animation->setEasingCurve(QEasingCurve::OutCubic);
        }
        animation->stop();
        animation->setDuration(kMoveDurationMs);
        animation->setStartValue(tile->pos());
        animation->setEndValue(target);
        animation->start();
    }
}

void SoundGrid::resizeEvent(QResizeEvent *event)
{
    QScrollArea::resizeEvent(event);
    relayout(false);
}

// ---------------------------------------------------------------------------
// Contents
// ---------------------------------------------------------------------------

void SoundGrid::setItems(const QList<GridItem> &items)
{
    // The tiles are reused: recreating them at every little thing would
    // reset the hover state and get in the way of the animations.
    while (m_tiles.size() > items.size()) {
        SoundTile *tile = m_tiles.takeLast();
        // The folder can change while a tile is in the hand.
        if (tile == m_dragTile) {
            m_dragTile = nullptr;
        }
        if (tile == m_pressTile) {
            m_pressTile = nullptr;
        }
        if (QPropertyAnimation *animation = m_animations.take(tile)) {
            animation->stop();
            animation->deleteLater();
        }
        tile->deleteLater();
    }
    while (m_tiles.size() < items.size()) {
        auto *tile = new SoundTile(m_canvas);
        tile->installEventFilter(this);
        tile->setEditMode(m_editMode);
        tile->show();
        m_tiles.append(tile);
    }

    for (int i = 0; i < items.size(); ++i) {
        const GridItem &item = items.at(i);
        SoundTile *tile = m_tiles.at(i);
        tile->setData(item.path, item.title, item.duration, item.hasCue);
        tile->setGainPercent(item.gainPercent);
        tile->setShortcut(item.shortcut);
        tile->setImagePath(item.imagePath);
        tile->setSquare(m_style == Style::Squares);
        tile->setSelected(item.path == m_selected);
        tile->setPlaying(item.path == m_playing);
    }

    // While a mouse button is held down, nothing is moved: the tile would
    // travel out from under the cursor and the click would not count.
    relayout(false);
}

QStringList SoundGrid::order() const
{
    QStringList paths;
    paths.reserve(m_tiles.size());
    for (const SoundTile *tile : m_tiles) {
        paths.append(tile->path());
    }
    return paths;
}

void SoundGrid::updateDuration(const QString &path, const QString &duration)
{
    for (SoundTile *tile : m_tiles) {
        if (tile->path() == path) {
            tile->setDuration(duration);
            return;
        }
    }
}

void SoundGrid::updateShortcut(const QString &path, const QString &text)
{
    for (SoundTile *tile : m_tiles) {
        if (tile->path() == path) {
            tile->setShortcut(text);
            return;
        }
    }
}

void SoundGrid::updateImage(const QString &path, const QString &imagePath)
{
    for (SoundTile *tile : m_tiles) {
        if (tile->path() == path) {
            tile->setImagePath(imagePath);
            return;
        }
    }
}

void SoundGrid::updateGain(const QString &path, int percent)
{
    for (SoundTile *tile : m_tiles) {
        if (tile->path() == path) {
            tile->setGainPercent(percent);
            return;
        }
    }
}

void SoundGrid::followMoves(const QHash<QString, QString> &moved)
{
    m_selected = moved.value(m_selected, m_selected);
    m_playing  = moved.value(m_playing, m_playing);
}

void SoundGrid::setPlayingPath(const QString &path)
{
    if (m_playing == path) {
        return;
    }
    m_playing = path;
    for (SoundTile *tile : m_tiles) {
        tile->setPlaying(tile->path() == path);
    }
}

void SoundGrid::setSelectedPath(const QString &path)
{
    m_selected = path;
    for (SoundTile *tile : m_tiles) {
        tile->setSelected(tile->path() == path);
    }
}

void SoundGrid::setEditMode(bool on)
{
    m_editMode = on;
    for (SoundTile *tile : m_tiles) {
        tile->setEditMode(on);
    }
}

// ---------------------------------------------------------------------------
// Dragging
// ---------------------------------------------------------------------------

void SoundGrid::beginDrag(SoundTile *tile, const QPoint &grabOffset)
{
    m_dragTile = tile;
    m_grabOffset = grabOffset;
    m_dragIndex = m_tiles.indexOf(tile);
    m_orderDirty = false;

    if (QPropertyAnimation *animation = m_animations.value(tile)) {
        animation->stop();
    }

    tile->setDragging(true);
    tile->raise(); // above the rest, or it slides under its neighbours
}

void SoundGrid::updateDrag(const QPoint &canvasPos)
{
    if (!m_dragTile) {
        return;
    }

    m_dragTile->move(canvasPos - m_grabOffset);

    // The target cell is worked out from the tile's centre rather than
    // the cursor: that way the rearrangement happens where the tile
    // visually is.
    const QPoint center = m_dragTile->pos() + QPoint(m_dragTile->width() / 2,
                                                     m_dragTile->height() / 2);
    const int target = slotAt(center);

    if (target != m_dragIndex && target >= 0) {
        m_tiles.move(m_dragIndex, target);
        m_dragIndex = target;
        m_orderDirty = true;
        relayout(true); // the neighbours part
    }

    // Auto-scrolling when the drag reaches an edge.
    const int viewY = canvasPos.y() - verticalScrollBar()->value();
    // Beyond the top edge the category tabs begin, and going there is a
    // different intention.
    if (viewY >= 0 && viewY < 40) {
        verticalScrollBar()->setValue(verticalScrollBar()->value() - 8);
    } else if (viewY > viewport()->height() - 40) {
        verticalScrollBar()->setValue(verticalScrollBar()->value() + 8);
    }
}

void SoundGrid::endDrag(const QPoint &globalPos)
{
    if (!m_dragTile) {
        return;
    }

    SoundTile *tile = m_dragTile;
    m_dragTile = nullptr;
    tile->setDragging(false);

    const bool outside = !viewport()->rect().contains(viewport()->mapFromGlobal(globalPos));
    if (outside && onDroppedOutside && onDroppedOutside(tile->path(), globalPos)) {
        // The sound has left for another category and the grid has been
        // rebuilt already; the order it passed through on the way out means
        // nothing.
        m_orderDirty = false;
        return;
    }

    // The tile travels to its cell rather than teleporting.
    const QPoint target = slotPosition(m_dragIndex);
    QPropertyAnimation *&animation = m_animations[tile];
    if (!animation) {
        animation = new QPropertyAnimation(tile, "pos", this);
        animation->setEasingCurve(QEasingCurve::OutCubic);
    }
    animation->stop();
    animation->setDuration(kMoveDurationMs);
    animation->setStartValue(tile->pos());
    animation->setEndValue(target);
    animation->start();

    if (m_orderDirty) {
        Q_EMIT orderChanged(order());
    }
    m_orderDirty = false;
}

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------

bool SoundGrid::eventFilter(QObject *watched, QEvent *event)
{
    auto *tile = qobject_cast<SoundTile *>(watched);

    switch (event->type()) {
    case QEvent::MouseButtonPress: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (!tile) {
            break;
        }
        if (mouse->button() == Qt::RightButton) {
            // Outside editing mode a right click previews the sound in
            // your own headphones — to check it is the right one without
            // sending it to the other end. The rename and move menu lives
            // in editing mode, where it belongs.
            if (!m_editMode) {
                Q_EMIT previewRequested(tile->path());
                return true;
            }

            // The key comes first: people assign them in batches, over
            // many sounds in a row, and aiming for the bottom of the menu
            // every time is torture. Renaming and moving are done one at a
            // time and rarely.
            // By value: while the menu is open the folder may change, and the
            // tile under the cursor become another sound or go altogether.
            const QString path = tile->path();

            QMenu menu;
            QAction *key    = menu.addAction(tr("Hotkey…"));
            QAction *image  = menu.addAction(tr("Picture…"));
            QAction *noImage = tile->hasImage() ? menu.addAction(tr("Remove picture")) : nullptr;
            menu.addSeparator();
            QAction *rename = menu.addAction(tr("Rename…"));
            QAction *move   = menu.addAction(tr("Move to category…"));
            QAction *chosen = menu.exec(mouse->globalPosition().toPoint());
            if (!chosen) {
                return true;
            }
            if (chosen == rename) {
                Q_EMIT renameRequested(path);
            } else if (chosen == move) {
                Q_EMIT moveToCategoryRequested(path);
            } else if (chosen == key) {
                Q_EMIT shortcutRequested(path);
            } else if (chosen == image) {
                Q_EMIT imageRequested(path);
            } else if (chosen == noImage) {
                Q_EMIT imageRemoveRequested(path);
            }
            return true;
        }
        if (mouse->button() != Qt::LeftButton) {
            break;
        }

        // The bottom line of a square tile is an invitation to assign a
        // key. It behaves as a button and does not start the sound.
        if (tile->isShortcutArea(mouse->position().toPoint())) {
            Q_EMIT shortcutRequested(tile->path());
            return true;
        }

        setSelectedPath(tile->path());
        Q_EMIT selectionChanged(tile->path());

        m_pressTile = tile;
        m_pressPoint = tile->mapTo(m_canvas, mouse->position().toPoint());
        return true;
    }

    case QEvent::MouseMove: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        const QPoint canvasPos = tile
            ? tile->mapTo(m_canvas, mouse->position().toPoint())
            : mouse->position().toPoint();

        if (m_dragTile) {
            updateDrag(canvasPos);
            Q_EMIT dragMoved(mouse->globalPosition().toPoint());
            return true;
        }

        // Dragging is only possible in editing mode — in ordinary use a
        // click that slips must not rearrange a sound.
        if (m_editMode && m_pressTile
            && (mouse->buttons() & Qt::LeftButton)
            && (canvasPos - m_pressPoint).manhattanLength()
                   >= QApplication::startDragDistance()) {
            beginDrag(m_pressTile, m_pressPoint - m_pressTile->pos());
            updateDrag(canvasPos);
            return true;
        }
        break;
    }

    case QEvent::MouseButtonRelease: {
        if (m_dragTile) {
            endDrag(static_cast<QMouseEvent *>(event)->globalPosition().toPoint());
            m_pressTile = nullptr;
            return true;
        }

        m_pressTile = nullptr;
        break;
    }

    case QEvent::Wheel: {
        // The wheel on its own scrolls the list — that is its main job,
        // and it must not be taken away: with fifty sounds every scroll
        // would accidentally turn the volume.
        //
        // The volume goes on Ctrl only, as a shortcut to the slider in the
        // selected sound's panel.
        auto *wheel = static_cast<QWheelEvent *>(event);
        if (tile && (wheel->modifiers() & Qt::ControlModifier)) {
            Q_EMIT gainStepRequested(tile->path(), wheel->angleDelta().y() > 0 ? 5 : -5);
            return true;
        }
        break;
    }

    case QEvent::MouseButtonDblClick: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (tile && mouse->button() == Qt::LeftButton) {
            // In editing mode a double click renames; otherwise it plays.
            if (m_editMode) {
                Q_EMIT renameRequested(tile->path());
            } else {
                Q_EMIT activated(tile->path());
            }
            return true;
        }
        break;
    }

    default:
        break;
    }

    return QScrollArea::eventFilter(watched, event);
}

} // namespace sp
