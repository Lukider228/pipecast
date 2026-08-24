#include "ui/CategoryBar.h"

#include "ui/Theme.h"

#include <QAction>
#include <QButtonGroup>
#include <QContextMenuEvent>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QHBoxLayout>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QScrollBar>
#include <QToolButton>
#include <QWheelEvent>

#include <functional>

namespace sp {
namespace {

/// A category tab. A class of its own is needed solely to accept dragged
/// sounds — in every other respect it is an ordinary button.
class CategoryTab : public QToolButton {
public:
    CategoryTab(const QString &category, bool acceptsDrops, QWidget *parent)
        : QToolButton(parent)
        , m_category(category)
    {
        setCheckable(true);
        setCursor(Qt::PointingHandCursor);
        setAcceptDrops(acceptsDrops);
        setFocusPolicy(Qt::NoFocus);
    }

    const QString &category() const { return m_category; }

    std::function<void(const QStringList &)> onDrop;
    std::function<void(const QPoint &)>      onContextMenu;

protected:
    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (event->mimeData()->hasFormat(QLatin1String(CategoryBar::kMimeType))) {
            event->acceptProposedAction();
            m_hovered = true;
            update();
        }
    }

    void dragLeaveEvent(QDragLeaveEvent *) override
    {
        m_hovered = false;
        update();
    }

    void dropEvent(QDropEvent *event) override
    {
        m_hovered = false;
        update();

        const QByteArray data =
            event->mimeData()->data(QLatin1String(CategoryBar::kMimeType));
        const QStringList paths =
            QString::fromUtf8(data).split(QLatin1Char('\n'), Qt::SkipEmptyParts);

        if (!paths.isEmpty() && onDrop) {
            onDrop(paths);
        }
        event->acceptProposedAction();
    }

    void contextMenuEvent(QContextMenuEvent *event) override
    {
        if (onContextMenu) {
            onContextMenu(event->globalPos());
        }
        event->accept();
    }

    void paintEvent(QPaintEvent *event) override
    {
        QToolButton::paintEvent(event);
        if (m_hovered) {
            // Highlighting the drop target: without it there is no
            // telling exactly where the sound will land when there are
            // many tabs.
            QPainter painter(this);
            painter.setPen(QPen(palette().color(QPalette::Highlight), 2));
            painter.drawRoundedRect(rect().adjusted(1, 1, -1, -1), 8, 8);
        }
    }

private:
    QString m_category;
    bool    m_hovered = false;
};

} // namespace

CategoryBar::CategoryBar(QWidget *parent)
    : QScrollArea(parent)
{
    setWidgetResizable(true);
    setFrameShape(QFrame::NoFrame);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    m_content = new QWidget(this);
    m_layout = new QHBoxLayout(m_content);
    m_layout->setContentsMargins(6, 4, 6, 4);
    m_layout->setSpacing(4);
    m_layout->addStretch(1);

    setWidget(m_content);

    m_group = new QButtonGroup(this);
    m_group->setExclusive(true);

    applyStyle();
}

QSize CategoryBar::sizeHint() const
{
    return {200, m_content ? m_content->sizeHint().height() : 40};
}

void CategoryBar::applyStyle()
{
    // Pills instead of standard buttons.
    //
    // The selected tab is painted in our violet rather than
    // palette(highlight): the system blue next to violet sliders looked
    // like a part from somewhere else and broke the sense that the
    // application has one accent.
    setStyleSheet(QStringLiteral(R"(
        QToolButton {
            border: none;
            border-radius: 9px;
            padding: 5px 12px;
            color: palette(text);
            background: rgba(128, 128, 128, 0.16);
        }
        QToolButton:hover {
            background: rgba(%2, 0.35);
        }
        QToolButton:checked {
            background: %1;
            color: #FFFFFF;
            font-weight: bold;
        }
        QToolButton:checked:hover {
            background: %3;
        }
    )").arg(Theme::accent().name(),
            QStringLiteral("%1, %2, %3").arg(Theme::accent().red())
                                        .arg(Theme::accent().green())
                                        .arg(Theme::accent().blue()),
            Theme::accentHover().name()));
}

QToolButton *CategoryBar::addTab(const QString &label, const QString &category, int count)
{
    auto *tab = new CategoryTab(category, !category.isNull(), m_content);
    tab->setText(count > 0 ? QStringLiteral("%1  %2").arg(label).arg(count) : label);

    tab->onDrop = [this, category](const QStringList &paths) {
        Q_EMIT soundsDropped(category, paths);
    };

    // Only real subfolders get a menu: "All" is not a folder, and the
    // root one cannot be renamed or moved, as it is always first.
    const bool isRealFolder = !category.isNull() && category != m_rootLabel;
    tab->onContextMenu = [this, category, isRealFolder](const QPoint &where) {
        QMenu menu;

        if (isRealFolder) {
            QAction *rename = menu.addAction(tr("Rename folder…"));
            connect(rename, &QAction::triggered, this,
                    [this, category] { Q_EMIT renameRequested(category); });

            QAction *left = menu.addAction(tr("Move left"));
            connect(left, &QAction::triggered, this,
                    [this, category] { Q_EMIT moveRequested(category, -1); });

            QAction *right = menu.addAction(tr("Move right"));
            connect(right, &QAction::triggered, this,
                    [this, category] { Q_EMIT moveRequested(category, 1); });

            menu.addSeparator();
        }

        if (!category.isNull()) {
            QAction *open = menu.addAction(tr("Open folder"));
            connect(open, &QAction::triggered, this,
                    [this, category] { Q_EMIT openFolderRequested(category); });
        }

        if (!menu.isEmpty()) {
            menu.exec(where);
        }
    };

    connect(tab, &QToolButton::clicked, this, [this, category] {
        if (m_current != category) {
            m_current = category;
            Q_EMIT categoryChanged(category);
        }
    });

    m_group->addButton(tab);
    m_layout->insertWidget(m_layout->count() - 1, tab);
    return tab;
}

void CategoryBar::setCategories(const QString &root, const QStringList &categories,
                                const QHash<QString, int> &counts, const QString &all)
{
    m_allLabel = all;
    m_rootLabel = root;

    // Tear the old tabs down.
    while (m_layout->count() > 1) {
        QLayoutItem *item = m_layout->takeAt(0);
        if (QWidget *w = item->widget()) {
            m_group->removeButton(qobject_cast<QAbstractButton *>(w));
            w->deleteLater();
        }
        delete item;
    }

    // On the very first fill we select the root folder rather than "All":
    // that is the main list, while "All" is wanted occasionally and by
    // choice.
    if (!m_hasCurrent) {
        m_current = root;
        m_hasCurrent = true;
    }

    QToolButton *toCheck = nullptr;

    // The root folder comes first — it is the main working list.
    QToolButton *rootTab = addTab(root, root, counts.value(root));
    if (m_current == root) {
        toCheck = rootTab;
    }

    for (const QString &category : categories) {
        if (category == root) {
            continue;
        }
        QToolButton *tab = addTab(category, category, counts.value(category));
        if (m_current == category) {
            toCheck = tab;
        }
    }

    // "All" goes last and accepts no drops: "drop into all" means
    // nothing.
    int total = 0;
    for (auto it = counts.begin(); it != counts.end(); ++it) {
        total += it.value();
    }
    QToolButton *allTab = addTab(all, QString(), total);

    // "+" at the end of the bar: create a new category in the same place
    // where the categories are visible, rather than in a separate settings
    // menu.
    auto *addTabButton = new QToolButton(m_content);
    addTabButton->setText(QStringLiteral("+"));
    addTabButton->setCursor(Qt::PointingHandCursor);
    addTabButton->setFocusPolicy(Qt::NoFocus);
    addTabButton->setToolTip(tr("Create a category — a subfolder will appear "
                                "in the sounds folder"));
    connect(addTabButton, &QToolButton::clicked, this,
            [this] { Q_EMIT addCategoryRequested(); });
    m_layout->insertWidget(m_layout->count() - 1, addTabButton);
    if (m_current.isNull()) {
        toCheck = allTab;
    }

    if (!toCheck) {
        toCheck = rootTab;
    }
    toCheck->setChecked(true);

    // The category may have disappeared along with the last sound in it —
    // then whichever became highlighted is the selected one.
    const QString restored = static_cast<CategoryTab *>(toCheck)->category();
    if (restored != m_current) {
        m_current = restored;
        Q_EMIT categoryChanged(m_current);
    }
}

void CategoryBar::setCurrentCategory(const QString &category)
{
    m_current = category;
    m_hasCurrent = true;

    const auto buttons = m_group->buttons();
    for (QAbstractButton *button : buttons) {
        auto *tab = static_cast<CategoryTab *>(button);
        if (tab->category() == category) {
            tab->setChecked(true);
            ensureWidgetVisible(tab);
            return;
        }
    }
}

void CategoryBar::wheelEvent(QWheelEvent *event)
{
    // The wheel scrolls the bar sideways: it has nowhere to go
    // vertically, and reaching for a scrollbar for the sake of two tabs is
    // awkward.
    QScrollBar *bar = horizontalScrollBar();
    const int delta = event->angleDelta().y() != 0 ? event->angleDelta().y()
                                                   : event->angleDelta().x();
    bar->setValue(bar->value() - delta);
    event->accept();
}

} // namespace sp
