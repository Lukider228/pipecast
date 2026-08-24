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

/// Длительность переезда плитки на новое место. Достаточно, чтобы глаз
/// проследил движение, и достаточно мало, чтобы не ждать.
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
// Геометрия
// ---------------------------------------------------------------------------

int SoundGrid::columnCount() const
{
    const int width = viewport()->width();
    return std::max(1, (width - kGap) / (minTileWidth() + kGap));
}

int SoundGrid::tileWidth() const
{
    const int columns = columnCount();
    // Остаток от деления раздаётся колонкам, поэтому сетка занимает всю
    // ширину без пустой полосы у правого края.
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
            continue; // эта едет за курсором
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

        // Соседи расступаются плавно — именно это и делает перестановку
        // понятной: видно, кто куда поехал.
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
// Содержимое
// ---------------------------------------------------------------------------

void SoundGrid::setItems(const QList<GridItem> &items)
{
    // Плитки переиспользуем: пересоздание на каждый чих сбрасывало бы
    // наведение и мешало анимациям.
    while (m_tiles.size() > items.size()) {
        SoundTile *tile = m_tiles.takeLast();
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

    // Пока кнопка мыши зажата, ничего не двигаем: плитка уедет
    // из-под курсора, и щелчок не засчитается.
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
// Перетаскивание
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
    tile->raise(); // над остальными, иначе она уезжает под соседей
}

void SoundGrid::updateDrag(const QPoint &canvasPos)
{
    if (!m_dragTile) {
        return;
    }

    m_dragTile->move(canvasPos - m_grabOffset);

    // Целевую ячейку определяем по центру плитки, а не по курсору:
    // так перестановка происходит там, где плитка визуально стоит.
    const QPoint center = m_dragTile->pos() + QPoint(m_dragTile->width() / 2,
                                                     m_dragTile->height() / 2);
    const int target = slotAt(center);

    if (target != m_dragIndex && target >= 0) {
        m_tiles.move(m_dragIndex, target);
        m_dragIndex = target;
        m_orderDirty = true;
        relayout(true); // соседи расступаются
    }

    // Автопрокрутка, когда тащат к краю.
    const int viewY = canvasPos.y() - verticalScrollBar()->value();
    if (viewY < 40) {
        verticalScrollBar()->setValue(verticalScrollBar()->value() - 8);
    } else if (viewY > viewport()->height() - 40) {
        verticalScrollBar()->setValue(verticalScrollBar()->value() + 8);
    }
}

void SoundGrid::endDrag()
{
    if (!m_dragTile) {
        return;
    }

    SoundTile *tile = m_dragTile;
    m_dragTile = nullptr;
    tile->setDragging(false);

    // Плитка доезжает до своей ячейки, а не телепортируется.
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
// События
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
            // Вне режима правки ПКМ прослушивает звук себе в наушники —
            // проверить, тот ли это звук, не отправляя его собеседнику.
            // Меню переименования и переноса живёт в режиме правки, где
            // ему и место.
            if (!m_editMode) {
                Q_EMIT previewRequested(tile->path());
                return true;
            }

            // Клавиша первым пунктом: назначают их пачками, подряд по
            // многим звукам, и каждый раз целиться в низ меню — мучение.
            // Переименование и перенос делают поштучно и редко.
            QMenu menu;
            QAction *key    = menu.addAction(tr("Горячая клавиша…"));
            QAction *image  = menu.addAction(tr("Картинка…"));
            menu.addSeparator();
            QAction *rename = menu.addAction(tr("Переименовать…"));
            QAction *move   = menu.addAction(tr("Переместить в категорию…"));
            QAction *chosen = menu.exec(mouse->globalPosition().toPoint());
            if (chosen == rename) {
                Q_EMIT renameRequested(tile->path());
            } else if (chosen == move) {
                Q_EMIT moveToCategoryRequested(tile->path());
            } else if (chosen == key) {
                Q_EMIT shortcutRequested(tile->path());
            } else if (chosen == image) {
                Q_EMIT imageRequested(tile->path());
            }
            return true;
        }
        if (mouse->button() != Qt::LeftButton) {
            break;
        }

        // Нижняя строка квадратной плитки — приглашение назначить
        // клавишу. Ведёт себя как кнопка и не запускает звук.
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
            return true;
        }

        // Тащить можно только в режиме редактирования — в обычной работе
        // промах мимо клика не должен переставлять звук.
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
            endDrag();
            m_pressTile = nullptr;
            return true;
        }

        m_pressTile = nullptr;
        break;
    }

    case QEvent::Wheel: {
        // Колесо само по себе прокручивает список — это его основная
        // работа, и отбирать её нельзя: на полусотне звуков каждая
        // прокрутка случайно крутила бы громкость.
        //
        // Громкость — только с Ctrl, как ускоритель к ползунку в панели
        // выбранного звука.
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
            // В режиме правки двойной щелчок переименовывает, иначе играет.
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
