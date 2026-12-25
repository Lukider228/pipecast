#pragma once

#include <QScrollArea>
#include <QStringList>

class QHBoxLayout;
class QToolButton;
class QButtonGroup;

namespace sp {

/// A horizontal bar of categories — like the folders in Telegram.
///
/// The tab order is not alphabetical but meaningful: "Main folder" first,
/// because that is the main working list, then the subfolder sets, and
/// "All" last. That one is needed rarely, for searching everything at
/// once, and should not be what opens by default.
///
/// In editing mode a tile can be dragged onto a tab — the file moves into
/// that folder.
class CategoryBar : public QScrollArea {
    Q_OBJECT

public:
    explicit CategoryBar(QWidget *parent = nullptr);

    /// Set the list of tabs. `counts` is how many sounds are in each, and
    /// is written beside the name.
    ///
    /// `root` is the caption of the root folder, placed first.
    /// `all` is the caption of "all categories", placed last.
    void setCategories(const QString &root, const QStringList &categories,
                       const QHash<QString, int> &counts, const QString &all);

    /// An empty string means "All" is selected.
    QString currentCategory() const { return m_current; }
    void setCurrentCategory(const QString &category);

    /// The tab a dragged sound would land on at this point, highlighted
    /// while it is there. Null means none: either there is no tab under the
    /// point, or it is "All", which is not a place.
    ///
    /// The grid drags its tile by hand rather than through QDrag, so the
    /// tabs are asked where the cursor is instead of being sent events.
    QString highlightDropTarget(const QPoint &globalPos);
    void clearDropTarget();

    QSize sizeHint() const override;

Q_SIGNALS:
    void categoryChanged(const QString &category);

    /// A right click on a tab: the category's menu items.
    void renameRequested(const QString &category);
    void moveRequested(const QString &category, int delta);
    void openFolderRequested(const QString &category);
    /// "+" was pressed — create a new category (a subfolder).
    void addCategoryRequested();

protected:
    void wheelEvent(QWheelEvent *event) override;

private:
    QToolButton *addTab(const QString &label, const QString &category, int count);
public:
    /// Rebuild the styles for a new colour scheme.
    void applyStyle();

private:

    QWidget      *m_content = nullptr;
    QHBoxLayout  *m_layout  = nullptr;
    QButtonGroup *m_group   = nullptr;

    /// An empty string means "All" here, so "nothing chosen yet" has to
    /// be marked with a flag of its own.
    QString m_current;
    bool    m_hasCurrent = false;
    QString m_allLabel;
    QString m_rootLabel;
};

} // namespace sp
