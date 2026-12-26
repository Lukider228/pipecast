#pragma once

#include "core/Sound.h"

#include <QFileSystemWatcher>
#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>

#include <optional>

namespace sp {

/// The sound library: what lies in the folder plus everything you have
/// set up about those sounds (cue points, volume, hotkey).
///
/// The settings live in a separate JSON file and are keyed by the file's
/// path, while the folder stays an ordinary folder — you can throw files
/// into it however you like, straight from a file manager, and the
/// application picks them up by itself.
class SoundLibrary : public QObject {
    Q_OBJECT

public:
    explicit SoundLibrary(QObject *parent = nullptr);
    ~SoundLibrary() override;

    /// Rescan the folder. The settings of existing sounds are preserved.
    void setRootPath(const QString &path);
    QString rootPath() const { return m_rootPath; }

    /// Look through the folder again. What has not been here before goes to the
    /// end of its category. So does what is listed: files that have just been
    /// put there, which may be remembered from an earlier time.
    void rescan(const QStringList &added = {});

    const QList<Sound> &sounds() const { return m_sounds; }

    /// Categories = subfolders, plus a section of its own for the sounds
    /// lying directly in the root of the folder. Without it the root
    /// sounds would only be visible together with all the rest.
    QStringList categories() const;

    /// What the root folder's section is called in the interface. The
    /// sounds themselves keep an empty category — that is still the truth
    /// about where they lie.
    static QString rootCategoryLabel();

    /// Whether there are any sounds in the root at all.
    bool hasRootSounds() const;

    Sound *soundAt(int index);
    const Sound *soundAt(int index) const;

    /// A sound by its file path, or null. The pointer lives until the next
    /// libraryChanged(); what has to be remembered longer is the path.
    Sound *find(const QString &path) { return soundAt(indexOfPath(path)); }

    /// A sound's index by its file path, or −1.
    int indexOfPath(const QString &path) const;

    /// Add files by copying them into the library folder.
    /// Returns the paths of those that were added successfully.
    QStringList importFiles(const QStringList &paths, const QString &category);

    /// Remember a new order of sounds within a category.
    /// The list holds the paths in the order they should go in now.
    void reorderCategory(const QString &category, const QStringList &pathsInOrder);

    /// Move a sound to another category, that is, physically move the
    /// file into the corresponding subfolder. An empty category is the
    /// root. It goes to the end there or, taken back, to the place it had:
    /// the order() from before. Returns false if the file could not be moved.
    bool moveToCategory(int soundIndex, const QString &category, std::optional<int> place = {});

    /// Rename a sound. The file on disk is renamed as well — the library
    /// and the folder must not drift apart.
    /// Returns false if the name is already taken.
    bool renameSound(int soundIndex, const QString &newTitle, QString *error = nullptr);

    /// Rename a category, that is, a subfolder on disk.
    /// The root one cannot be renamed.
    bool renameCategory(const QString &oldName, const QString &newName, QString *error = nullptr);

    /// How the root folder is written in a saved order. Its name on the screen
    /// is translated, and an order must survive a change of language.
    static QString rootToken() { return QStringLiteral("."); }

    /// The order set by the user, the root folder among the rest as
    /// rootToken(). Categories not listed here come after the listed ones, in
    /// alphabetical order; a root that is not listed comes first.
    void setCategoryOrder(const QStringList &order);
    QStringList categoryOrder() const { return m_categoryOrder; }

    /// Create an empty category, that is, a subfolder.
    bool createCategory(const QString &name, QString *error = nullptr);

    /// Move a sound's file to the trash. Returns where it went, or nothing if
    /// it did not work. The settings are kept: putBack() returns the sound
    /// exactly as it was.
    QString moveToTrash(int soundIndex);
    bool putBack(const QString &trashed, const QString &path);

    /// The sounds nothing was known about until now, since the last time this
    /// was asked.
    QStringList takeNewcomers();

    /// Save the user's settings to disk.
    void save() const;
    /// The same, once the hand has let go: a slider changes its value a hundred
    /// times on its way, and every write waits for the disk.
    void saveSoon() { m_saveTimer.start(); }

Q_SIGNALS:
    /// Files have been moved by us: old path → new path. Arrives before
    /// libraryChanged(), when the library already knows the new paths.
    ///
    /// A path is what a sound is known by everywhere — its settings, its
    /// key, what is selected and what is playing. Whoever remembers one has
    /// to listen here. Following a rename used to be up to the caller, and
    /// of the three ways to move a file only one did it: the other two lost
    /// the key.
    void pathsMoved(const QHash<QString, QString> &moved);
    /// The list has changed wholesale — the interface has to rebuild its
    /// model. Every Sound pointer and index from before is void.
    void libraryChanged();

private:
    /// Rescan after moving files. The settings under the new paths have to
    /// be in m_savedSettings already.
    void rescanMoved(const QHash<QString, QString> &moved, const QStringList &added = {});
    void load();
    void scanDirectory(const QString &dir, const QString &category);
    /// Returns those who have just arrived: `added`, and everybody unknown.
    QSet<QString> applySavedSettings(const QStringList &added);
    void sort(const QSet<QString> &arrived = {});
    /// Make the end of the category the place of those who have arrived.
    void settleIn(const QSet<QString> &arrived);
    QString settingsFilePath() const;

    QString      m_rootPath;
    QList<Sound> m_sounds;

    /// Settings keyed by file path. Kept for vanished files too: if a
    /// sound was taken out of the folder for a while and brought back, the
    /// cue points are not lost.
    QHash<QString, QJsonObject> m_savedSettings;

    /// The subfolders as they lie on disk — including the empty ones.
    /// The categories come from here rather than from which sounds have
    /// which category set: otherwise a folder just created in a file
    /// manager would not appear until something was put into it.
    QStringList m_folders;
    QStringList m_categoryOrder;
    QStringList m_newcomers;

    QFileSystemWatcher m_watcher;
    QTimer             m_rescanTimer;
    QTimer             m_saveTimer;
};

} // namespace sp
