#pragma once

#include "ui/Motion.h"

#include <QHash>
#include <QMap>
#include <QStringList>
#include <QWidget>

class QAbstractButton;
class QLineEdit;
class QScrollArea;
class QVBoxLayout;

namespace sp {

class CategoryRow;
class NavButton;

/// The places of the program. The sounds are one of them; which of their
/// categories is open is a separate matter.
enum class Place { Sounds, Catalog, Speech, Air, Settings };

/// The left edge of the window: the categories, and under them everything
/// else there is. Nothing in the program is more than one press away from
/// here, and nothing here changes its meaning.
class Sidebar : public QWidget {
    Q_OBJECT
public:
    explicit Sidebar(QWidget *parent = nullptr);

    /// The root folder is called `root`; `all` is the section that shows
    /// everything. The current category stays if it is still there.
    void setCategories(const QStringList &categories, const QString &root, const QString &all);
    /// A category is recognised by the colour of its waves. It is chosen in the
    /// category's menu, which opens at a press on the colour itself.
    void setHues(const QHash<QString, int> &hues);
    /// Something to stand at the foot, under the places: in sight always.
    void setFoot(QWidget *foot);

    /// Null means "all of them".
    QString currentCategory() const { return m_category; }
    /// Without a signal: for restoring what was open last time.
    void setCurrentCategory(const QString &category);

    Place place() const { return m_place; }
    void setPlace(Place place);
    /// While a search is on, no category is lit: the results come from all.
    void setSearching(bool searching);
    void setOnAir(bool on);

    /// Light the category under this point as the one a sound would be dropped
    /// into. Returns it, or null.
    QString highlightDropTarget(const QPoint &globalPos);
    void clearDropTarget();
    /// Where the colour of a category stands, on the screen; and something has
    /// just landed there.
    QPoint spotOf(const QString &category) const;
    void land(const QString &category);

    QSize sizeHint() const override { return {188, 400}; }

Q_SIGNALS:
    void categoryChanged(const QString &category);
    void placeRequested(Place place);
    void categoryCreated(const QString &name);
    void categoryRenamed(const QString &category, const QString &name);
    void hueChosen(const QString &category, int hue);
    void openFolderRequested(const QString &category);
    /// The categories have been rearranged by hand, the root folder included.
    void orderChanged(const QStringList &categories);
    /// Files from outside have been dropped on a category.
    void filesDropped(const QStringList &files, const QString &category);

protected:
    void paintEvent(QPaintEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    friend class CategoryRow;
    void relayout(bool animated);
    void refreshLights();
    void openMenu(CategoryRow *row, const QPoint &globalPos);
    /// Type a name right in the list: over a category to rename it, or, with
    /// no category, over the button that makes a new one.
    void beginEdit(const QString &category);
    void endEdit(bool keep);
    void beginDrag(CategoryRow *row, int grabY);
    void dragTo(const QPoint &globalPos);
    void endDrag();

    QScrollArea         *m_scroll = nullptr;
    QWidget             *m_list = nullptr;
    QList<CategoryRow *> m_rows;
    QAbstractButton     *m_add = nullptr;
    QVBoxLayout         *m_layout = nullptr;
    QWidget             *m_foot = nullptr;
    bool                 m_footSpaced = false;
    QMap<Place, NavButton *> m_places;

    QString m_root;
    QString m_category;
    bool    m_hasCategory = false;
    Place   m_place = Place::Sounds;
    bool    m_searching = false;

    QLineEdit   *m_edit = nullptr;
    QString      m_edited;

    CategoryRow *m_dragged = nullptr;
    int          m_grabY = 0;
    bool         m_moved = false;
};

} // namespace sp
