#include "ui/Sidebar.h"

#include "ui/Controls.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QDragEnterEvent>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPropertyAnimation>
#include <QScrollArea>
#include <QScrollBar>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidgetAction>

#include <functional>

namespace sp {
namespace {

constexpr int kRowHeight = 34;
constexpr int kRowStep   = 36;
/// How far from the left edge of a row its colour is still its colour.
constexpr int kColourZone = 32;
constexpr int kMoveMs    = 180;

} // namespace

/// One category.
class CategoryRow : public QWidget {
public:
    CategoryRow(const QString &category, const QString &name, bool real, Sidebar *bar, QWidget *parent)
        : QWidget(parent), category(category), name(name), real(real), m_bar(bar)
    {
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setMouseTracking(true);
        setAcceptDrops(real);
        setAccessibleName(name);
        setToolTip(QString());
    }

    QString category; ///< null for "all sounds"
    QString name;
    bool    real;     ///< a folder one can put things into
    bool    root = false;
    int     hue = 0;
    Motion  lit{this, 160};
    Motion  hover{this};
    Motion  target{this, 100};
    Motion  lifted{this, 120};
    Motion  dot{this, 100}; ///< the mouse is on its colour
    QPropertyAnimation *slide = nullptr;

protected:
    void enterEvent(QEnterEvent *) override { hover.to(1); }
    void leaveEvent(QEvent *) override { hover.to(0); dot.to(0); }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton) {
            m_pressed = event->position().toPoint();
            m_held = true;
        }
    }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_held) {
            const bool over = real && event->position().x() < kColourZone;
            dot.to(over ? 1 : 0);
            setToolTip(over ? QCoreApplication::translate("sp::Sidebar", "Choose the colour") : QString());
            return;
        }
        if (!m_bar->m_dragged && real
            && std::abs(event->position().y() - m_pressed.y()) >= QApplication::startDragDistance()) {
            m_bar->beginDrag(this, m_pressed.y());
        }
        if (m_bar->m_dragged == this) {
            m_bar->dragTo(event->globalPosition().toPoint());
        }
    }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        const bool held = m_held;
        m_held = false;
        if (m_bar->m_dragged == this) {
            m_bar->endDrag();
            return;
        }
        if (!held || event->button() != Qt::LeftButton || !rect().contains(event->position().toPoint())) {
            return;
        }
        if (real && event->position().x() < kColourZone) {
            // On the colour: whoever wants another one presses it.
            m_bar->openMenu(this, mapToGlobal(QPoint(0, height() + 4)));
            return;
        }
        // The open one shows its menu instead: pressing it again would change
        // nothing, and the arrow on it says that there is one.
        const bool open = m_bar->m_place == Place::Sounds && !m_bar->m_searching
                       && m_bar->m_category == category && m_bar->m_category.isNull() == category.isNull();
        if (open) {
            if (real) {
                m_bar->openMenu(this, mapToGlobal(QPoint(0, height() + 4)));
            }
            return;
        }
        m_bar->m_category = category;
        m_bar->m_place = Place::Sounds;
        m_bar->refreshLights();
        Q_EMIT m_bar->categoryChanged(category);
    }
    void contextMenuEvent(QContextMenuEvent *event) override
    {
        if (real) {
            m_bar->openMenu(this, event->globalPos());
        }
    }

    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (event->mimeData()->hasUrls()) {
            event->acceptProposedAction();
            target.to(1);
        }
    }
    void dragLeaveEvent(QDragLeaveEvent *) override { target.to(0); }
    void dropEvent(QDropEvent *event) override
    {
        target.to(0);
        QStringList files;
        for (const QUrl &url : event->mimeData()->urls()) {
            if (url.isLocalFile()) {
                files << url.toLocalFile();
            }
        }
        event->acceptProposedAction();
        Q_EMIT m_bar->filesDropped(files, category);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Look &l = Theme::now();
        const QRectF body = rect();

        if (lifted.value() > 0) {
            Draw::round(painter, body, 6, Theme::faded(l.hover, lifted.value()));
        }
        Draw::round(painter, body, 6, Theme::faded(l.tile, lit.value()));
        if (target.value() > 0) {
            Draw::outline(painter, body, 6, Theme::faded(l.text, target.value()), 2);
        }

        const QRectF spot(13, (height() - 11) / 2.0, 11, 11);
        if (real) {
            const qreal grown = dot.value() * 2;
            Draw::round(painter, spot.adjusted(-grown, -grown, grown, grown), 3 + grown / 2, Theme::hue(hue));
        } else {
            Draw::outline(painter, spot, 3, l.mute, 1.4);
        }

        const QColor ink = Theme::mix(l.mute, l.text, std::max({lit.value(), hover.value(), lifted.value()}));
        const int right = real ? 32 : 10;
        const QFont font = Theme::text(16);
        painter.setFont(font);
        painter.setPen(ink);
        painter.drawText(QRect(37, 0, width() - 37 - right, height()), Qt::AlignLeft | Qt::AlignVCenter,
                         QFontMetrics(font).elidedText(name, Qt::ElideRight, width() - 37 - right));
        if (real && lit.value() > 0) {
            Icons::paint(painter, Icon::Down, QRectF(width() - 26, (height() - 16) / 2, 16, 16),
                         Theme::faded(l.mute, lit.value()));
        }
    }

private:
    Sidebar *m_bar;
    QPoint   m_pressed;
    bool     m_held = false;
};

/// Makes a new category. Stands in line with them: the plus where they have
/// their colour, the word where they have their name.
class AddRow : public QAbstractButton {
public:
    using QAbstractButton::QAbstractButton;

protected:
    void enterEvent(QEnterEvent *event) override { m_hover.to(1); QAbstractButton::enterEvent(event); }
    void leaveEvent(QEvent *event) override { m_hover.to(0); QAbstractButton::leaveEvent(event); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const Look &l = Theme::now();
        const QColor ink = Theme::mix(l.mute, l.text, m_hover.value());
        Draw::round(painter, rect(), 6, Theme::faded(l.tile, m_hover.value()));
        Icons::paint(painter, Icon::Plus, QRectF(10, (height() - 17) / 2, 17, 17), ink);
        painter.setFont(Theme::text(16));
        painter.setPen(ink);
        painter.drawText(QRect(37, 0, width() - 40, height()), Qt::AlignLeft | Qt::AlignVCenter, text());
        if (hasFocus()) {
            Draw::focus(painter, rect(), 6);
        }
    }

private:
    Motion m_hover{this};
};

/// The colours a category can have, to press one.
class HueRow : public QWidget {
public:
    HueRow(int current, QWidget *parent) : QWidget(parent), m_current(current)
    {
        setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
        setFixedSize(count() * kStep + 16, 42);
        setAccessibleName(QCoreApplication::translate("sp::Sidebar", "Colour"));
    }
    std::function<void(int)> onChosen;
    static QPoint centreOf(int index) { return {8 + index * kStep + kStep / 2, 21}; }

protected:
    void mouseMoveEvent(QMouseEvent *event) override
    {
        const int over = at(event->position().toPoint());
        if (over != m_over) {
            m_over = over;
            update();
        }
    }
    void leaveEvent(QEvent *) override { m_over = -1; update(); }
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        const int chosen = at(event->position().toPoint());
        if (chosen >= 0 && onChosen) {
            onChosen(chosen);
        }
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        for (int i = 0; i < count(); ++i) {
            const QRectF spot(centreOf(i) - QPointF(10, 10), QSizeF(20, 20));
            Draw::round(painter, spot, 5, Theme::hue(i));
            if (i == m_current || i == m_over) {
                Draw::outline(painter, spot.adjusted(-4, -4, 4, 4), 8,
                              i == m_current ? Theme::now().text : Theme::now().mute, 2);
            }
        }
    }

private:
    static constexpr int kStep = 33;
    static int count() { return int(Theme::now().hues.size()); }
    static int at(const QPoint &point)
    {
        const int index = (point.x() - 8) / kStep;
        return point.x() >= 8 && index < count() ? index : -1;
    }
    int m_current;
    int m_over = -1;
};

// ---------------------------------------------------------------------------

Sidebar::Sidebar(QWidget *parent)
    : QWidget(parent)
{
    setFixedWidth(188);
    auto *layout = new QVBoxLayout(this);
    m_layout = layout;
    layout->setContentsMargins(10, 54, 10, 10);
    layout->setSpacing(2);

    m_scroll = new QScrollArea(this);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // Seen as soon as there is more than fits: without it the last categories
    // would simply not be there.
    m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_list = new QWidget(m_scroll);
    m_scroll->setWidget(m_list);
    m_scroll->viewport()->installEventFilter(this);

    m_add = new AddRow(m_list);
    m_add->setText(tr("Category"));
    m_add->setToolTip(tr("New category (a folder for sounds)"));
    m_add->setCursor(Qt::PointingHandCursor);
    m_add->setFocusPolicy(Qt::TabFocus);
    connect(m_add, &QAbstractButton::clicked, this, [this] { beginEdit({}); });
    m_edit = new QLineEdit(m_list);
    m_edit->hide();
    m_edit->installEventFilter(this);
    layout->addWidget(m_scroll, 1);
    layout->addSpacing(8);

    const struct { Icon icon; QString name; Place place; } places[] = {
        {Icon::Get,  tr("Catalog"),  Place::Catalog},
        {Icon::Say,  tr("Speech"),   Place::Speech},
        {Icon::Cast, tr("On air"),   Place::Air},
        {Icon::Gear, tr("Settings"), Place::Settings},
    };
    for (const auto &p : places) {
        auto *row = new NavButton(p.icon, p.name, this);
        row->setBadge(tr("live"), false);
        connect(row, &QAbstractButton::clicked, this, [this, place = p.place] {
            Q_EMIT placeRequested(place);
        });
        m_places.insert(p.place, row);
        layout->addWidget(row);
    }
}

void Sidebar::setCategories(const QStringList &categories, const QString &root, const QString &all)
{
    m_root = root;
    QStringList names = categories;
    names.append(QString()); // "all" is always last, and is no folder

    // The rows are reused by name: one that is about to be renamed or pushed
    // aside has to be seen moving, not blinking.
    QList<CategoryRow *> rows;
    for (const QString &category : names) {
        CategoryRow *found = nullptr;
        for (CategoryRow *row : std::as_const(m_rows)) {
            if (row->category == category && row->category.isNull() == category.isNull()) {
                found = row;
            }
        }
        if (found) {
            m_rows.removeOne(found);
        } else {
            const bool real = !category.isNull();
            found = new CategoryRow(category, real ? category : all, real, this, m_list);
            found->show();
        }
        found->root = category == root;
        rows.append(found);
    }
    for (CategoryRow *row : std::as_const(m_rows)) {
        if (row == m_dragged) {
            m_dragged = nullptr;
        }
        row->hide();
        row->deleteLater();
    }
    const bool first = m_rows.isEmpty() && !m_hasCategory;
    m_rows = rows;

    // On the very first fill the main folder is opened rather than "all": it
    // is the list people work with.
    if (!m_hasCategory) {
        m_category = root;
        m_hasCategory = true;
    }
    if (!m_category.isNull() && !categories.contains(m_category)) {
        m_category = root;
        Q_EMIT categoryChanged(m_category);
    }
    relayout(!first);
    refreshLights();
}

void Sidebar::setFoot(QWidget *foot)
{
    m_foot = foot;
    foot->setParent(this);
    if (!m_footSpaced) {
        m_footSpaced = true;
        m_layout->addSpacing(16);
    }
    m_layout->addWidget(foot);
    m_layout->setContentsMargins(10, 54, 10, 8);
}

void Sidebar::setHues(const QHash<QString, int> &hues)
{
    for (CategoryRow *row : std::as_const(m_rows)) {
        row->hue = hues.value(row->category);
        row->update();
    }
}

void Sidebar::relayout(bool animated)
{
    const int width = std::max(60, m_scroll->viewport()->width());
    int y = 0;
    for (CategoryRow *row : std::as_const(m_rows)) {
        row->resize(width, kRowHeight);
        const QPoint at(0, y);
        y += kRowStep;
        if (row == m_dragged) {
            continue; // this one follows the hand
        }
        if (!row->slide) {
            row->slide = new QPropertyAnimation(row, "pos", row);
            row->slide->setEasingCurve(QEasingCurve::OutCubic);
        }
        const bool fresh = row->pos().isNull() && y > kRowStep;
        if (!animated || fresh || !isVisible() || Motion::speed() <= 0) {
            row->slide->stop();
            row->move(at);
        } else if (row->pos() != at) {
            row->slide->stop();
            row->slide->setDuration(int(kMoveMs * Motion::speed()));
            row->slide->setStartValue(row->pos());
            row->slide->setEndValue(at);
            row->slide->start();
        }
    }
    m_add->setGeometry(0, y, width, kRowHeight);
    m_list->resize(width, y + kRowStep + 2);
}

void Sidebar::refreshLights()
{
    for (CategoryRow *row : std::as_const(m_rows)) {
        const bool on = m_place == Place::Sounds && !m_searching && row->category == m_category
                     && row->category.isNull() == m_category.isNull();
        row->lit.to(on ? 1 : 0);
    }
    for (auto it = m_places.constBegin(); it != m_places.constEnd(); ++it) {
        it.value()->setLit(it.key() == m_place && !m_searching);
    }
}

void Sidebar::setCurrentCategory(const QString &category)
{
    m_category = category;
    m_hasCategory = true;
    refreshLights();
    for (CategoryRow *row : std::as_const(m_rows)) {
        if (row->category == category && row->category.isNull() == category.isNull()) {
            m_scroll->ensureWidgetVisible(row, 0, kRowStep);
        }
    }
}

void Sidebar::setPlace(Place place) { m_place = place; refreshLights(); }
void Sidebar::setSearching(bool searching) { m_searching = searching; refreshLights(); }

void Sidebar::setOnAir(bool on) { m_places.value(Place::Air)->setBadge(tr("live"), on); }

void Sidebar::openMenu(CategoryRow *row, const QPoint &globalPos)
{
    QMenu menu(this);
    menu.setAttribute(Qt::WA_TranslucentBackground);
    // The category is remembered by name: while the menu is open the folders
    // may change on disk, and the row be gone.
    const QString category = row->category;
    auto *hues = new HueRow(row->hue, &menu);
    hues->onChosen = [this, category, &menu](int hue) {
        menu.close();
        Q_EMIT hueChosen(category, hue);
    };
    auto *colours = new QWidgetAction(&menu);
    colours->setDefaultWidget(hues);
    menu.addAction(colours);
    menu.addSeparator();
    if (!row->root) {
        // The main folder is the sounds folder itself. Its name is not ours to
        // change.
        menu.addAction(Icons::icon(Icon::Pen, Theme::now().mute), tr("Rename…"), this,
                       [this, category] { beginEdit(category); });
    }
    menu.addAction(Icons::icon(Icon::Folder, Theme::now().mute), tr("Open the folder"), this,
                   [this, category] { Q_EMIT openFolderRequested(category); });
    menu.exec(globalPos);
}

// ---------------------------------------------------------------------------
// Rearranging by hand
// ---------------------------------------------------------------------------

void Sidebar::beginDrag(CategoryRow *row, int grabY)
{
    if (!m_rows.contains(row)) {
        return; // its folder has just gone, and the row is on its way out
    }
    m_dragged = row;
    m_grabY = grabY;
    m_moved = false;
    if (row->slide) {
        row->slide->stop();
    }
    row->raise();
    row->lifted.to(1);
    row->setCursor(Qt::ClosedHandCursor);
}

void Sidebar::dragTo(const QPoint &globalPos)
{
    if (!m_dragged) {
        return;
    }
    // "All sounds" is not a folder and has no place to be put before.
    const int last = int(m_rows.size()) - 2;
    const int top = m_list->mapFromGlobal(globalPos).y() - m_grabY;
    m_dragged->move(0, std::clamp(top, -6, last * kRowStep + 6));

    const int from = int(m_rows.indexOf(m_dragged));
    const int to = std::clamp((m_dragged->y() + kRowStep / 2) / kRowStep, 0, last);
    if (to != from) {
        m_rows.move(from, to);
        m_moved = true;
        relayout(true);
    }

    // Reaching the edge of a long list scrolls it.
    const int y = m_scroll->viewport()->mapFromGlobal(globalPos).y();
    QScrollBar *bar = m_scroll->verticalScrollBar();
    if (y < 14) {
        bar->setValue(bar->value() - 6);
    } else if (y > m_scroll->viewport()->height() - 14) {
        bar->setValue(bar->value() + 6);
    }
}

void Sidebar::endDrag()
{
    CategoryRow *row = m_dragged;
    m_dragged = nullptr;
    if (!row) {
        return;
    }
    row->lifted.to(0);
    row->setCursor(Qt::PointingHandCursor);
    relayout(true);
    if (m_moved) {
        QStringList order;
        for (const CategoryRow *r : std::as_const(m_rows)) {
            if (r->real) {
                order << r->category;
            }
        }
        Q_EMIT orderChanged(order);
    }
}

QString Sidebar::highlightDropTarget(const QPoint &globalPos)
{
    // A row scrolled out of view is still a widget with a geometry, so the
    // list itself is checked first.
    const bool inside = m_scroll->viewport()->rect().contains(
        m_scroll->viewport()->mapFromGlobal(globalPos));
    QString found;
    for (CategoryRow *row : std::as_const(m_rows)) {
        const bool hit = inside && row->real && row->rect().contains(row->mapFromGlobal(globalPos));
        row->target.to(hit ? 1 : 0);
        if (hit) {
            found = row->category;
        }
    }
    return found;
}

void Sidebar::clearDropTarget()
{
    for (CategoryRow *row : std::as_const(m_rows)) {
        row->target.to(0);
    }
}

QPoint Sidebar::spotOf(const QString &category) const
{
    for (const CategoryRow *row : m_rows) {
        if (row->category == category && row->real) {
            return row->mapToGlobal(QPoint(18, row->height() / 2));
        }
    }
    return {};
}

void Sidebar::land(const QString &category)
{
    for (CategoryRow *row : std::as_const(m_rows)) {
        if (row->category == category && row->real) {
            row->dot.jump(3);
            row->dot.to(0, 380);
        }
    }
}

void Sidebar::beginEdit(const QString &category)
{
    QRect where = m_add->geometry();
    if (!category.isNull()) {
        for (const CategoryRow *row : std::as_const(m_rows)) {
            if (row->category == category) {
                where = row->geometry();
            }
        }
    }
    m_edited = category;
    m_edit->setText(category);
    m_edit->setPlaceholderText(tr("Name"));
    m_edit->setAccessibleName(tr("The name of the category"));
    m_edit->setGeometry(0, where.y(), m_list->width(), kRowHeight);
    m_edit->show();
    m_edit->raise();
    m_edit->setFocus();
    m_edit->selectAll();
}

void Sidebar::endEdit(bool keep)
{
    if (!m_edit->isVisible()) {
        return;
    }
    const QString name = m_edit->text().trimmed();
    m_edit->hide();
    window()->setFocus();
    if (!keep || name.isEmpty() || name == m_edited) {
        return;
    }
    if (m_edited.isNull()) {
        Q_EMIT categoryCreated(name);
    } else {
        Q_EMIT categoryRenamed(m_edited, name);
    }
}

bool Sidebar::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_edit) {
        if (event->type() == QEvent::KeyPress) {
            const int key = static_cast<QKeyEvent *>(event)->key();
            if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Escape) {
                endEdit(key != Qt::Key_Escape);
                return true;
            }
        } else if (event->type() == QEvent::FocusOut) {
            // A new category with nothing decided about it is dropped; a name
            // that has been changed is kept.
            endEdit(!m_edited.isNull());
        }
    }
    if (watched == m_scroll->viewport() && event->type() == QEvent::Resize) {
        relayout(false);
    }
    return QWidget::eventFilter(watched, event);
}

void Sidebar::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const Look &l = Theme::now();
    painter.fillRect(rect(), l.side);
    painter.fillRect(QRect(width() - 1, 0, 1, height()), l.line);

    if (m_foot && m_foot->parentWidget() == this && m_foot->isVisible()) {
        painter.fillRect(QRect(18, m_foot->y() - 10, width() - 37, 1), l.line);
    }

    Icons::logo(painter, QRectF(18, 12, 30, 30));
    painter.setFont(Theme::title(22, 700));
    painter.setPen(l.text);
    painter.drawText(QRect(58, 11, width() - 62, 32), Qt::AlignLeft | Qt::AlignVCenter,
                     QStringLiteral("Pipecast"));
}

} // namespace sp
