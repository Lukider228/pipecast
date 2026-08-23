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

/// Вкладка категории. Отдельный класс нужен только ради приёма
/// перетаскиваемых звуков — во всём остальном это обычная кнопка.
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
            // Подсветка цели перетаскивания: без неё непонятно, куда
            // именно упадёт звук, когда вкладок много.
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
    // Таблетки вместо стандартных кнопок.
    //
    // Выбранная вкладка красится нашим фиолетовым, а не palette(highlight):
    // системный синий рядом с фиолетовыми ползунками выглядел как чужая
    // деталь и сбивал ощущение, что акцент в приложении один.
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

    // Меню только у настоящих подпапок: «Все» — не папка, а корневую
    // переименовать или подвинуть нельзя, она всегда первая.
    const bool isRealFolder = !category.isNull() && category != m_rootLabel;
    tab->onContextMenu = [this, category, isRealFolder](const QPoint &where) {
        QMenu menu;

        if (isRealFolder) {
            QAction *rename = menu.addAction(tr("Переименовать папку…"));
            connect(rename, &QAction::triggered, this,
                    [this, category] { Q_EMIT renameRequested(category); });

            QAction *left = menu.addAction(tr("Сдвинуть влево"));
            connect(left, &QAction::triggered, this,
                    [this, category] { Q_EMIT moveRequested(category, -1); });

            QAction *right = menu.addAction(tr("Сдвинуть вправо"));
            connect(right, &QAction::triggered, this,
                    [this, category] { Q_EMIT moveRequested(category, 1); });

            menu.addSeparator();
        }

        if (!category.isNull()) {
            QAction *open = menu.addAction(tr("Открыть папку"));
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

    // Сносим старые вкладки.
    while (m_layout->count() > 1) {
        QLayoutItem *item = m_layout->takeAt(0);
        if (QWidget *w = item->widget()) {
            m_group->removeButton(qobject_cast<QAbstractButton *>(w));
            w->deleteLater();
        }
        delete item;
    }

    // При самом первом заполнении выбираем корневую папку, а не «Все»:
    // основной список — именно она, а «Все» нужна изредка и по желанию.
    if (!m_hasCurrent) {
        m_current = root;
        m_hasCurrent = true;
    }

    QToolButton *toCheck = nullptr;

    // Корневая папка первой — это основной рабочий список.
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

    // «Все» последней и без приёма перетаскивания: «бросить во все»
    // не значит ничего.
    int total = 0;
    for (auto it = counts.begin(); it != counts.end(); ++it) {
        total += it.value();
    }
    QToolButton *allTab = addTab(all, QString(), total);

    // «+» в конце полосы: создать новую категорию там же, где их видно,
    // а не в отдельном меню настроек.
    auto *addTabButton = new QToolButton(m_content);
    addTabButton->setText(QStringLiteral("+"));
    addTabButton->setCursor(Qt::PointingHandCursor);
    addTabButton->setFocusPolicy(Qt::NoFocus);
    addTabButton->setToolTip(tr("Создать категорию — появится подпапка "
                                "в папке со звуками"));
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

    // Категория могла исчезнуть вместе с последним звуком в ней —
    // тогда выбранной становится та, что подсветилась.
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
    // Колесо прокручивает полосу вбок: вертикально ей ехать некуда,
    // а тянуться к полосе прокрутки ради двух вкладок неудобно.
    QScrollBar *bar = horizontalScrollBar();
    const int delta = event->angleDelta().y() != 0 ? event->angleDelta().y()
                                                   : event->angleDelta().x();
    bar->setValue(bar->value() - delta);
    event->accept();
}

} // namespace sp
