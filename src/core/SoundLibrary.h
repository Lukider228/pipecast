#pragma once

#include "core/Sound.h"

#include <QFileSystemWatcher>
#include <QHash>
#include <QList>
#include <QObject>
#include <QStringList>
#include <QTimer>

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

    void rescan();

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
    /// root. Returns false if the file could not be moved.
    bool moveToCategory(int soundIndex, const QString &category);

    /// Rename a sound. The file on disk is renamed as well — the library
    /// and the folder must not drift apart.
    /// Returns false if the name is already taken.
    /// `newPath` is filled in with where the file ended up: on success
    /// rescan() recreates the Sound objects, and the old pointer must not
    /// be touched any more.
    bool renameSound(int soundIndex, const QString &newTitle, QString *error = nullptr,
                     QString *newPath = nullptr);

    /// Rename a category, that is, a subfolder on disk.
    /// The root one cannot be renamed.
    bool renameCategory(const QString &oldName, const QString &newName, QString *error = nullptr);

    /// The tab order set by the user. Categories not listed here come
    /// after the listed ones, in alphabetical order.
    void setCategoryOrder(const QStringList &order);
    QStringList categoryOrder() const { return m_categoryOrder; }

    /// Save the user's settings to disk.
    void save() const;

Q_SIGNALS:
    /// The list has changed wholesale — the interface has to rebuild its
    /// model.
    void libraryChanged();
    /// One sound has changed (cue points, volume, duration).
    void soundChanged(int index);

private:
    void load();
    void scanDirectory(const QString &dir, const QString &category);
    void applySavedSettings();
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

    QFileSystemWatcher m_watcher;
    QTimer             m_rescanTimer;
};

} // namespace sp
