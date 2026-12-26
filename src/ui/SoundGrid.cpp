#include "ui/SoundGrid.h"

#include "ui/Controls.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QScrollBar>
#include <QWheelEvent>

#include <algorithm>

namespace sp {
namespace {

/// How long a tile takes to travel to a new place. Long enough for the eye to
/// follow, short enough not to be a wait.
constexpr int kMoveMs = 180;

} // namespace

SoundGrid::SoundGrid(WaveCache *waves, QWidget *parent)
    : QScrollArea(parent)
    , m_waves(waves)
{
    setFrameShape(QFrame::NoFrame);
    setWidgetResizable(false);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setFocusPolicy(Qt::NoFocus);

    m_canvas = new QWidget(this);
    setWidget(m_canvas);
    m_canvas->installEventFilter(this);

    m_footer = new Button(Icon::Get, QString(), m_canvas, Button::Kind::Tile);
    m_footer->hide();
    connect(m_footer, &QAbstractButton::clicked, this, &SoundGrid::footerClicked);

    connect(m_waves, &WaveCache::ready, this, [this](const QString &path) {
        if (SoundTile *tile = tileFor(path)) {
            tile->setWave(m_waves->get(path));
        }
    });
    connect(Theme::notifier(), &Theme::Notifier::changed, this, [this] {
        for (SoundTile *tile : std::as_const(m_tiles)) {
            tile->refreshWave();
        }
    });
}

// ---------------------------------------------------------------------------
// Geometry
// ---------------------------------------------------------------------------

int SoundGrid::columnCount() const
{
    const int width = viewport()->width() - kSide * 2 + kGap;
    // Rows are for reading names down a column. Past a certain width a second
    // column is worth more than longer waves.
    const int least = m_style == Style::Rows ? 520 : viewport()->width() < 480 ? 150 : 196;
    return std::max(m_style == Style::Rows ? 1 : 2, width / (least + kGap));
}

int SoundGrid::tileWidth() const
{
    const int columns = columnCount();
    // The remainder is shared out among the columns: the grid takes the full
    // width, with no empty strip at the right edge.
    return (viewport()->width() - kSide * 2 - kGap * (columns - 1)) / columns;
}

QPoint SoundGrid::slotPosition(int index) const
{
    const int columns = columnCount();
    return {kSide + (index % columns) * (tileWidth() + kGap),
            2 + (index / columns) * (tileHeight() + rowGap())};
}

int SoundGrid::slotAt(const QPoint &point) const
{
    const int columns = columnCount();
    const int column = std::clamp((point.x() - kSide) / (tileWidth() + kGap), 0, columns - 1);
    const int row = std::max(0, (point.y() - 2) / (tileHeight() + rowGap()));
    return std::clamp(row * columns + column, 0, int(m_tiles.size()) - 1);
}

void SoundGrid::slideTo(SoundTile *tile, const QPoint &target)
{
    if (tile->pos() == target) {
        return;
    }
    if (Motion::speed() <= 0 || !tile->isVisible()) {
        tile->move(target);
        return;
    }
    // The neighbours part smoothly — that is exactly what makes a
    // rearrangement legible: it can be seen who went where.
    QPropertyAnimation *&animation = m_animations[tile];
    if (!animation) {
        animation = new QPropertyAnimation(tile, "pos", this);
        animation->setEasingCurve(QEasingCurve::OutCubic);
    }
    animation->stop();
    animation->setDuration(int(kMoveMs * Motion::speed()));
    animation->setStartValue(tile->pos());
    animation->setEndValue(target);
    animation->start();
}

void SoundGrid::measureNames()
{
    const QFontMetrics metrics(Theme::title(18));
    QList<int> widths;
    for (const SoundTile *tile : std::as_const(m_tiles)) {
        widths.append(metrics.horizontalAdvance(tile->title()) + (tile->hasImage() ? 32 : 0) + tile->markWidth() + 4);
    }
    std::sort(widths.begin(), widths.end());
    m_usualName = widths.isEmpty() ? 200 : widths.at(widths.size() * 4 / 5);
    m_longestName = widths.isEmpty() ? 200 : widths.last();
}

/// The names get what they need, and the waves begin right after them. It used
/// to be a share of the width: in a window as wide as the screen the names
/// stood at one end, their waves at the other, and between them was nothing.
int SoundGrid::nameWidth() const
{
    // One name as long as a sentence does not move all the others away from
    // their waves.
    const int wanted = std::min(m_longestName, m_usualName * 3 / 2);
    return std::clamp(wanted, 120, std::max(120, tileWidth() - SoundTile::kRowRest - 28 - 170));
}

void SoundGrid::relayout(bool animated)
{
    const int width = tileWidth();
    const int names = nameWidth();
    for (int i = 0; i < m_tiles.size(); ++i) {
        SoundTile *tile = m_tiles.at(i);
        if (tile == m_dragTile) {
            continue; // this one travels with the cursor
        }
        tile->setNameWidth(names);
        tile->resize(width, tileHeight());
        if (animated) {
            slideTo(tile, slotPosition(i));
        } else {
            if (QPropertyAnimation *animation = m_animations.value(tile)) {
                animation->stop();
            }
            tile->move(slotPosition(i));
        }
    }

    int cells = int(m_tiles.size());
    if (m_footer->isVisibleTo(m_canvas)) {
        const QPoint at = slotPosition(cells);
        m_footer->setHeight(tileHeight());
        m_footer->setGeometry(at.x(), at.y(), width, tileHeight());
        ++cells;
    }
    const int columns = columnCount();
    const int rows = (cells + columns - 1) / columns;
    const int height = 2 + rows * (tileHeight() + rowGap()) + kSide - rowGap();
    m_canvas->resize(viewport()->width(), std::max(height, viewport()->height()));
}

void SoundGrid::resizeEvent(QResizeEvent *event)
{
    QScrollArea::resizeEvent(event);
    relayout(false);
}

void SoundGrid::setStyle(Style style)
{
    if (m_style == style) {
        return;
    }
    m_style = style;
    for (SoundTile *tile : std::as_const(m_tiles)) {
        tile->setRow(style == Style::Rows);
    }
    relayout(false);
    for (int i = 0; i < m_tiles.size(); ++i) {
        m_tiles.at(i)->appear(std::min(i, 14) * 9);
    }
}

// ---------------------------------------------------------------------------
// Contents
// ---------------------------------------------------------------------------

void SoundGrid::setItems(const QList<GridItem> &items, bool fresh)
{
    // A tile is only a place; after this it may stand for another sound. Were
    // the drag to go on, that other one would be carried off.
    cancelDrag();
    // The tiles are reused: recreating them at every little thing would reset
    // what is under the mouse and cut the animations short.
    while (m_tiles.size() > items.size()) {
        SoundTile *tile = m_tiles.takeLast();
        if (QPropertyAnimation *animation = m_animations.take(tile)) {
            animation->stop();
            animation->deleteLater();
        }
        tile->hide();
        tile->deleteLater();
    }
    while (m_tiles.size() < items.size()) {
        auto *tile = new SoundTile(m_canvas);
        tile->installEventFilter(this);
        tile->setRow(m_style == Style::Rows);
        tile->show();
        m_tiles.append(tile);
    }

    for (int i = 0; i < items.size(); ++i) {
        SoundTile *tile = m_tiles.at(i);
        tile->setItem(items.at(i));
        tile->setSelected(items.at(i).path == m_selected);
        if (fresh) {
            tile->appear(std::min(i, 14) * 9);
        }
    }
    measureNames();
    relayout(false);
    // After the geometry: a wave is fitted to the width it is drawn at.
    for (SoundTile *tile : std::as_const(m_tiles)) {
        tile->setWave(m_waves->get(tile->path()));
    }
    if (fresh) {
        verticalScrollBar()->setValue(0);
    }
    viewport()->update();
}

void SoundGrid::setFooter(const QString &text)
{
    m_footer->setText(text);
    m_footer->setVisible(!text.isEmpty());
    relayout(false);
}

void SoundGrid::setEmptyText(const QString &text)
{
    if (m_emptyText != text) {
        m_emptyText = text;
        m_canvas->update();
    }
}

SoundTile *SoundGrid::tileFor(const QString &path) const
{
    for (SoundTile *tile : m_tiles) {
        if (tile->path() == path) {
            return tile;
        }
    }
    return nullptr;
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

void SoundGrid::setSelectedPath(const QString &path)
{
    m_selected = path;
    for (SoundTile *tile : std::as_const(m_tiles)) {
        tile->setSelected(!path.isEmpty() && tile->path() == path);
    }
}

void SoundGrid::showVoices(const QList<Player::Voice> &voices)
{
    for (SoundTile *tile : std::as_const(m_tiles)) {
        const Player::Voice *found = nullptr;
        int copies = 0;
        for (const Player::Voice &voice : voices) {
            if (voice.path == tile->path()) {
                found = &voice;
                ++copies;
            }
        }
        tile->setCopies(copies);
        if (!found) {
            tile->setPlaying(SoundTile::Playing::No, 0);
            continue;
        }
        const qint64 total = found->data ? found->data->durationMs() : 0;
        tile->setPlaying(found->isHeardByOthers() ? SoundTile::Playing::ForAll
                                                  : SoundTile::Playing::ForMe,
                         total > 0 ? qreal(found->positionMs) / qreal(total) : 0);
    }
}

void SoundGrid::updateKey(const QString &path, const QString &key)
{
    if (SoundTile *tile = tileFor(path)) {
        tile->setKey(key);
    }
}

void SoundGrid::updateDuration(const QString &path, qint64 ms)
{
    if (SoundTile *tile = tileFor(path)) {
        tile->setDuration(ms);
    }
}

void SoundGrid::updateImage(const QString &path, const QString &imagePath)
{
    if (SoundTile *tile = tileFor(path)) {
        const bool had = tile->hasImage();
        tile->setImage(imagePath);
        if (m_style == Style::Rows && had != tile->hasImage()) {
            measureNames(); // it takes some of the room for the name
            relayout(false);
        }
    }
}

void SoundGrid::followMoves(const QHash<QString, QString> &moved)
{
    m_selected = moved.value(m_selected, m_selected);
}

bool SoundGrid::stepSelection(int key)
{
    int step = 0;
    switch (key) {
    case Qt::Key_Left:  step = -1; break;
    case Qt::Key_Right: step = 1; break;
    case Qt::Key_Up:    step = -columnCount(); break;
    case Qt::Key_Down:  step = columnCount(); break;
    default: return false;
    }
    if (m_tiles.isEmpty()) {
        return true;
    }
    SoundTile *now = tileFor(m_selected);
    const int from = now ? int(m_tiles.indexOf(now)) : -1;
    int to = from < 0 ? 0 : from + step;
    if (to < 0 || to >= m_tiles.size()) {
        to = std::abs(step) == 1 ? std::clamp(to, 0, int(m_tiles.size()) - 1) : from;
    }
    SoundTile *tile = m_tiles.at(to);
    setSelectedPath(tile->path());
    ensureWidgetVisible(tile, 0, tileHeight());
    Q_EMIT selectionChanged(tile->path());
    return true;
}

// ---------------------------------------------------------------------------
// Dragging
// ---------------------------------------------------------------------------

void SoundGrid::beginDrag(SoundTile *tile, const QPoint &grabOffset)
{
    m_dragTile = tile;
    m_grabOffset = grabOffset;
    m_dragIndex = int(m_tiles.indexOf(tile));
    m_orderDirty = false;
    if (QPropertyAnimation *animation = m_animations.value(tile)) {
        animation->stop();
    }
    tile->setDragging(true);
    tile->raise(); // above the rest, or it slides under its neighbours
    QApplication::setOverrideCursor(Qt::ClosedHandCursor);
}

void SoundGrid::updateDrag(const QPoint &canvasPos)
{
    if (!m_dragTile) {
        return;
    }
    m_dragTile->move(canvasPos - m_grabOffset);
    if (!m_canReorder) {
        return; // it can still be carried to a category
    }

    // The target cell is worked out from the tile's centre rather than from
    // the cursor: the rearrangement happens where the tile visually is.
    const QPoint centre = m_dragTile->pos() + m_dragTile->rect().center();
    if (m_canvas->rect().adjusted(-20, -20, 20, 20).contains(centre)) {
        const int target = slotAt(centre);
        if (target != m_dragIndex && target >= 0) {
            m_tiles.move(m_dragIndex, target);
            m_dragIndex = target;
            m_orderDirty = true;
            relayout(true); // the neighbours part
        }
    }

    // Reaching an edge scrolls the list.
    QScrollBar *bar = verticalScrollBar();
    const int viewY = canvasPos.y() - bar->value();
    if (viewY < 30) {
        bar->setValue(bar->value() - 8);
    } else if (viewY > viewport()->height() - 30) {
        bar->setValue(bar->value() + 8);
    }
}

void SoundGrid::cancelDrag()
{
    m_pressTile = nullptr;
    if (m_dragTile) {
        QApplication::restoreOverrideCursor();
        m_dragTile->setDragging(false);
        m_dragTile = nullptr;
        m_orderDirty = false;
    }
}

void SoundGrid::endDrag(const QPoint &globalPos)
{
    if (!m_dragTile) {
        return;
    }
    QApplication::restoreOverrideCursor();
    SoundTile *tile = m_dragTile;
    m_dragTile = nullptr;
    tile->setDragging(false);

    const bool outside = !viewport()->rect().contains(viewport()->mapFromGlobal(globalPos));
    if (outside && onDroppedOutside && onDroppedOutside(tile->path(), globalPos)) {
        // The sound has left for another category and the grid has been rebuilt
        // already; the order it passed through on the way out means nothing.
        m_orderDirty = false;
        return;
    }
    slideTo(tile, slotPosition(m_dragIndex)); // travels to its cell rather than teleporting
    if (m_orderDirty) {
        m_orderDirty = false;
        Q_EMIT orderChanged(order());
    }
}

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------

bool SoundGrid::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_canvas) {
        if (event->type() == QEvent::Paint && m_tiles.isEmpty() && !m_emptyText.isEmpty()) {
            QPainter painter(m_canvas);
            painter.setFont(Theme::text(16));
            painter.setPen(Theme::now().mute);
            const int top = m_footer->isVisibleTo(m_canvas) ? tileHeight() + 30 : 0;
            painter.drawText(QRect(40, top, m_canvas->width() - 80, viewport()->height() - top),
                             int(Qt::AlignCenter) | Qt::TextWordWrap, m_emptyText);
        }
        return QScrollArea::eventFilter(watched, event);
    }

    auto *tile = qobject_cast<SoundTile *>(watched);
    if (!tile) {
        return QScrollArea::eventFilter(watched, event);
    }

    switch (event->type()) {
    case QEvent::MouseButtonPress: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        const QString path = tile->path();
        if (mouse->button() == Qt::RightButton) {
            // The menu acts on what it is opened over, so the sound is shown
            // as well: there must be no doubt which one it is.
            setSelectedPath(path);
            Q_EMIT selectionChanged(path);
            Q_EMIT menuRequested(path, mouse->globalPosition().toPoint());
            return true;
        }
        if (mouse->button() != Qt::LeftButton) {
            break;
        }
        const SoundTile::Tool tool = tile->toolAt(mouse->position().toPoint());
        // Out of the search field: after a press on a sound the space bar is
        // meant for the sound.
        window()->setFocus(Qt::MouseFocusReason);
        setSelectedPath(path);
        Q_EMIT selectionChanged(path);
        if (tool == SoundTile::Tool::Listen) {
            Q_EMIT listenRequested(path);
            return true;
        }
        if (tool == SoundTile::Tool::Menu) {
            Q_EMIT menuRequested(path, tile->mapToGlobal(QPoint(tile->width() - 200, 42)));
            return true;
        }
        m_pressTile = tile;
        m_pressPoint = tile->mapTo(m_canvas, mouse->position().toPoint());
        return true;
    }

    case QEvent::MouseMove: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        const QPoint canvasPos = tile->mapTo(m_canvas, mouse->position().toPoint());
        if (m_dragTile) {
            updateDrag(canvasPos);
            Q_EMIT dragMoved(mouse->globalPosition().toPoint());
            return true;
        }
        // Well past the usual distance: a double click that slips by a few
        // pixels has to start the sound, not carry it away.
        if (m_pressTile && (mouse->buttons() & Qt::LeftButton)
            && (canvasPos - m_pressPoint).manhattanLength() >= QApplication::startDragDistance() * 3 / 2) {
            beginDrag(m_pressTile, m_pressPoint - m_pressTile->pos());
            updateDrag(canvasPos);
            return true;
        }
        break;
    }

    case QEvent::MouseButtonRelease:
        m_pressTile = nullptr;
        if (m_dragTile) {
            endDrag(static_cast<QMouseEvent *>(event)->globalPosition().toPoint());
            return true;
        }
        break;

    case QEvent::MouseButtonDblClick: {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::LeftButton) {
            if (tile->toolAt(mouse->position().toPoint()) == SoundTile::Tool::None) {
                tile->strike(mouse->position().toPoint());
                Q_EMIT activated(tile->path());
            }
            return true;
        }
        break;
    }

    case QEvent::Wheel: {
        // The wheel on its own scrolls the list — that is its job, and it must
        // not be taken away: with fifty sounds every scroll would turn some
        // volume by accident. The volume goes on Ctrl, as a shortcut to the
        // slider under the timeline.
        auto *wheel = static_cast<QWheelEvent *>(event);
        if (wheel->modifiers() & Qt::ControlModifier) {
            Q_EMIT gainStepRequested(tile->path(), wheel->angleDelta().y() > 0 ? 5 : -5);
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
