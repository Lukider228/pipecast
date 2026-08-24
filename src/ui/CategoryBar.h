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
/// A sound can be dragged onto a tab — the file moves into that folder.
class CategoryBar : public QScrollArea {
    Q_OBJECT

public:
    /// The MIME type for dragging sounds around inside the application.
    /// The data is file paths, one per line.
    static constexpr const char *kMimeType = "application/x-pipecast-sound";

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

    QSize sizeHint() const override;

Q_SIGNALS:
    void categoryChanged(const QString &category);

    /// Sounds with the paths `paths` were dragged onto the tab
    /// `category`. An empty category means "All" — nothing can be dropped
    /// there, and no signal arrives for it.
    void soundsDropped(const QString &category, const QStringList &paths);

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
