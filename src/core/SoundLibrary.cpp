#include "core/SoundLibrary.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeDatabase>
#include <QSaveFile>
#include <QStandardPaths>

#include <algorithm>

namespace sp {
namespace {

/// The extensions that make it obvious straight away that this is audio.
/// The list is not exhaustive — files with no extension or an unfamiliar
/// one are checked by their contents.
const QStringList kAudioSuffixes = {
    QStringLiteral("mp3"),  QStringLiteral("wav"),  QStringLiteral("ogg"),
    QStringLiteral("opus"), QStringLiteral("flac"), QStringLiteral("m4a"),
    QStringLiteral("aac"),  QStringLiteral("wma"),  QStringLiteral("aiff"),
    QStringLiteral("mp4"),  QStringLiteral("webm"), QStringLiteral("mkv"),
};

/// Does the file look like audio?
///
/// The sounds folder may hold a file with no extension at all — those are
/// identified by their contents, or they would simply vanish from the
/// list.
bool looksLikeAudio(const QFileInfo &info)
{
    const QString suffix = info.suffix().toLower();
    if (!suffix.isEmpty() && kAudioSuffixes.contains(suffix)) {
        return true;
    }

    static QMimeDatabase mimeDb;
    const QMimeType mime = mimeDb.mimeTypeForFile(info.absoluteFilePath(),
                                                  QMimeDatabase::MatchContent);
    const QString name = mime.name();
    return name.startsWith(QStringLiteral("audio/"))
        || name.startsWith(QStringLiteral("video/")); // from video we take the track
}

} // namespace

SoundLibrary::SoundLibrary(QObject *parent)
    : QObject(parent)
{
    load();

    // Files often arrive in a batch (an archive unpacked, a folder
    // copied). We rescan once everything has settled rather than on every
    // event.
    m_rescanTimer.setSingleShot(true);
    m_rescanTimer.setInterval(400);
    connect(&m_rescanTimer, &QTimer::timeout, this, [this] { rescan(); });
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(400);
    connect(&m_saveTimer, &QTimer::timeout, this, [this] { save(); });

    connect(&m_watcher, &QFileSystemWatcher::directoryChanged,
            this, [this] { m_rescanTimer.start(); });
}

SoundLibrary::~SoundLibrary()
{
    save();
}

QString SoundLibrary::settingsFilePath() const
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    QDir().mkpath(dir);
    return dir + QStringLiteral("/sounds.json");
}

void SoundLibrary::load()
{
    QFile file(settingsFilePath());
    if (!file.open(QIODevice::ReadOnly)) {
        return;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    const QJsonObject root = doc.object();
    const QJsonObject sounds = root.value(QStringLiteral("sounds")).toObject();

    for (auto it = sounds.begin(); it != sounds.end(); ++it) {
        m_savedSettings.insert(it.key(), it.value().toObject());
    }
}

void SoundLibrary::save() const
{
    QJsonObject sounds;

    // First put down what we remember about files that are missing right
    // now, then overlay the current state on top.
    for (auto it = m_savedSettings.begin(); it != m_savedSettings.end(); ++it) {
        sounds.insert(it.key(), it.value());
    }
    for (const Sound &sound : m_sounds) {
        sounds.insert(sound.path(), sound.toJson());
    }

    QJsonObject root{
        {QStringLiteral("version"), 1},
        {QStringLiteral("sounds"), sounds},
    };

    // Written through a temporary file: if the process dies mid-write,
    // the old settings stay intact instead of turning into a stump.
    // QSaveFile replaces the old file in one step; removing it first and
    // renaming after left an instant with no settings at all.
    QSaveFile file(settingsFilePath());
    if (!file.open(QIODevice::WriteOnly)) {
        return;
    }
    file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    file.commit();
}

void SoundLibrary::setRootPath(const QString &path)
{
    if (m_rootPath == path) {
        return;
    }

    if (!m_watcher.directories().isEmpty()) {
        m_watcher.removePaths(m_watcher.directories());
    }

    m_rootPath = path;
    rescan();
    if (m_newcomers.size() == m_sounds.size()) {
        // A whole collection seen for the first time is not an addition to
        // anything. Its volumes are left as they are.
        m_newcomers.clear();
    }
}

void SoundLibrary::rescan(const QStringList &added)
{
    rescanMoved({}, added);
}

void SoundLibrary::rescanMoved(const QHash<QString, QString> &moved, const QStringList &added)
{
    // Remember the current state so that rescanning does not throw away
    // cue points that were only just placed. What has been moved is already
    // written down under its new path; putting it back under the old one
    // would leave a ghost for the next file of that name to inherit.
    for (const Sound &sound : m_sounds) {
        if (!moved.contains(sound.path())) {
            m_savedSettings.insert(sound.path(), sound.toJson());
        }
    }

    m_sounds.clear();
    m_folders.clear();

    if (m_rootPath.isEmpty() || !QFileInfo(m_rootPath).isDir()) {
        Q_EMIT libraryChanged();
        return;
    }

    scanDirectory(m_rootPath, QString());

    // The settings are applied before sorting: the order arranged by
    // dragging is kept in them.
    const QSet<QString> arrived = applySavedSettings(added);
    sort(arrived);
    settleIn(arrived);

    if (!moved.isEmpty()) {
        save();
        Q_EMIT pathsMoved(moved);
    }
    Q_EMIT libraryChanged();
}

void SoundLibrary::scanDirectory(const QString &dir, const QString &category)
{
    QDir directory(dir);
    if (!m_watcher.directories().contains(dir)) {
        m_watcher.addPath(dir);
    }

    const QFileInfoList entries = directory.entryInfoList(
        QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);

    for (const QFileInfo &info : entries) {
        if (info.isDir()) {
            // A subfolder's name becomes a category; nested subfolders
            // merge into the top-level category, so the list does not turn
            // into a tree for the sake of being a tree.
            const QString sub = category.isEmpty() ? info.fileName() : category;

            // The folder is remembered at once, before we know whether
            // there are any sounds in it: an empty category has to be
            // visible too, or there is nothing to drag the first sound
            // into.
            if (category.isEmpty() && !m_folders.contains(sub)) {
                m_folders.append(sub);
            }
            scanDirectory(info.absoluteFilePath(), sub);
            continue;
        }

        if (info.fileName().startsWith(QLatin1Char('.'))) {
            continue;
        }
        if (!looksLikeAudio(info)) {
            continue;
        }

        Sound sound(info.absoluteFilePath());
        sound.setCategory(category);
        m_sounds.append(sound);
    }
}

QSet<QString> SoundLibrary::applySavedSettings(const QStringList &added)
{
    QSet<QString> arrived(added.begin(), added.end());
    for (Sound &sound : m_sounds) {
        const auto it = m_savedSettings.constFind(sound.path());
        if (it != m_savedSettings.constEnd()) {
            sound.applyJson(*it);
            if (arrived.contains(sound.path())) {
                sound.setOrder(-1); // the place it had when it was here before
            }
            continue;
        }
        arrived.insert(sound.path());
        if (!m_newcomers.contains(sound.path())) {
            m_newcomers.append(sound.path());
        }
    }
    return arrived;
}

void SoundLibrary::sort(const QSet<QString> &arrived)
{
    // The hand-arranged ones go in their own order and ahead of the rest;
    // everything the user has not touched follows in alphabetical order, and
    // those that have only just arrived come after everybody.
    const auto rank = [&arrived](const Sound &sound) {
        return arrived.contains(sound.path()) ? 2 : sound.order() < 0 ? 1 : 0;
    };
    std::sort(m_sounds.begin(), m_sounds.end(), [&rank](const Sound &a, const Sound &b) {
        if (a.category() != b.category()) {
            // Sounds from the root of the folder come first, then the
            // subfolders in alphabetical order.
            if (a.category().isEmpty() || b.category().isEmpty()) {
                return a.category().isEmpty();
            }
            return a.category().localeAwareCompare(b.category()) < 0;
        }
        const int first = rank(a);
        const int second = rank(b);
        if (first != second) {
            return first < second;
        }
        if (first == 0 && a.order() != b.order()) {
            return a.order() < b.order();
        }
        return a.title().localeAwareCompare(b.title()) < 0;
    });
}

void SoundLibrary::settleIn(const QSet<QString> &arrived)
{
    // Without numbers they would be back among the others by the next scan, by the
    // alphabet: that is how new sounds used to turn up anywhere but at the end. So
    // everybody in the category gets one, as if it had been arranged by hand just so.
    // A category that has come as a whole has nobody to go after and stays as it is.
    QSet<QString> grown;
    QSet<QString> old;
    for (const Sound &sound : m_sounds) {
        (arrived.contains(sound.path()) ? grown : old).insert(sound.category());
    }
    grown.intersect(old);
    if (grown.isEmpty()) {
        return;
    }
    QHash<QString, int> next;
    for (Sound &sound : m_sounds) {
        if (grown.contains(sound.category())) {
            int &place = next[sound.category()];
            // The gaps stay: whoever is taken back from the trash returns to its own.
            sound.setOrder(std::max(sound.order(), place));
            place = sound.order() + 1;
        }
    }
    saveSoon();
}

QString SoundLibrary::rootCategoryLabel()
{
    return tr("Main folder");
}

bool SoundLibrary::hasRootSounds() const
{
    for (const Sound &sound : m_sounds) {
        if (sound.category().isEmpty()) {
            return true;
        }
    }
    return false;
}

QStringList SoundLibrary::categories() const
{
    // The source of truth is the folders on disk rather than the
    // categories set on sounds. That way everything you do in a file
    // manager shows up in the application at once: create a folder and a
    // tab appears, delete it and the tab is gone.
    QStringList result = m_folders;
    result.sort();

    // The order the user arranged matters more than the alphabet.
    // Categories they have not touched follow after — otherwise a new
    // subfolder would stay out of sight until it was moved by hand.
    QStringList ordered;
    for (const QString &category : m_categoryOrder) {
        if (category == rootToken()) {
            ordered.append(rootCategoryLabel());
        } else if (result.removeAll(category) > 0) {
            ordered.append(category);
        }
    }
    // Until it has been moved, the root folder is at the head of the list: it
    // is not a subfolder but "everything else".
    if (!m_categoryOrder.contains(rootToken())) {
        ordered.prepend(rootCategoryLabel());
    }
    ordered.append(result);
    return ordered;
}

void SoundLibrary::setCategoryOrder(const QStringList &order)
{
    if (m_categoryOrder == order) {
        return;
    }
    m_categoryOrder = order;
    Q_EMIT libraryChanged();
}

bool SoundLibrary::renameSound(int soundIndex, const QString &newTitle, QString *error)
{
    auto fail = [error](const QString &message) {
        if (error) {
            *error = message;
        }
        return false;
    };

    Sound *sound = soundAt(soundIndex);
    const QString trimmed = newTitle.trimmed();
    if (!sound || trimmed.isEmpty()) {
        return false;
    }
    if (trimmed == sound->title()) {
        return true;
    }
    if (trimmed.contains(QLatin1Char('/'))) {
        return fail(tr("A file name cannot contain a slash."));
    }

    const QFileInfo info(sound->path());

    // The extension is preserved: it belongs to the file rather than to
    // the sound's name, and must not be lost in a rename.
    const QString suffix = info.suffix().isEmpty() ? QString()
                                                   : QLatin1Char('.') + info.suffix();
    const QString target = info.absolutePath() + QLatin1Char('/') + trimmed + suffix;

    if (QFile::exists(target)) {
        return fail(tr("A file with that name is already in this folder."));
    }
    if (!QFile::rename(sound->path(), target)) {
        return fail(tr("The file could not be renamed."));
    }

    // The settings are keyed by path, and the path has just changed.
    QJsonObject settings = sound->toJson();
    settings.remove(QStringLiteral("title"));
    const QString oldPath = sound->path();
    m_savedSettings.remove(oldPath);
    m_savedSettings.insert(target, settings);

    rescanMoved({{oldPath, target}});
    return true;
}

bool SoundLibrary::renameCategory(const QString &oldName, const QString &newName, QString *error)
{
    auto fail = [error](const QString &message) {
        if (error) {
            *error = message;
        }
        return false;
    };

    const QString trimmed = newName.trimmed();
    if (oldName.isEmpty() || trimmed.isEmpty() || oldName == trimmed) {
        return false;
    }
    if (trimmed.contains(QLatin1Char('/'))) {
        return fail(tr("A folder name cannot contain a slash."));
    }
    if (m_rootPath.isEmpty()) {
        return false;
    }

    const QString oldPath = m_rootPath + QLatin1Char('/') + oldName;
    const QString newPath = m_rootPath + QLatin1Char('/') + trimmed;

    if (QFileInfo::exists(newPath)) {
        return fail(tr("The folder \"%1\" already exists.").arg(trimmed));
    }
    if (!QDir().rename(oldPath, newPath)) {
        return fail(tr("The folder could not be renamed on disk."));
    }

    // Move the settings of every sound in this category over to the new
    // paths. The live state goes first: m_savedSettings is only as fresh as
    // the last scan, and cue points placed since then used to be lost here.
    for (const Sound &sound : m_sounds) {
        m_savedSettings.insert(sound.path(), sound.toJson());
    }
    QHash<QString, QString> movedPaths;
    const QStringList keys = m_savedSettings.keys();
    for (const QString &key : keys) {
        if (key.startsWith(oldPath + QLatin1Char('/'))) {
            QString moved = key;
            moved.replace(0, oldPath.size(), newPath);
            m_savedSettings.insert(moved, m_savedSettings.take(key));
            movedPaths.insert(key, moved);
        }
    }

    // And in the tab order too — otherwise the category would move to the
    // end.
    const int position = m_categoryOrder.indexOf(oldName);
    if (position >= 0) {
        m_categoryOrder[position] = trimmed;
    }

    rescanMoved(movedPaths);
    return true;
}

bool SoundLibrary::createCategory(const QString &name, QString *error)
{
    const auto fail = [error](const QString &message) {
        if (error) {
            *error = message;
        }
        return false;
    };
    const QString trimmed = name.trimmed();
    if (trimmed.isEmpty() || m_rootPath.isEmpty()) {
        return fail(tr("The folder could not be created on disk."));
    }
    // A leading dot would hide the folder, and the category with it.
    if (trimmed.contains(QLatin1Char('/')) || trimmed.startsWith(QLatin1Char('.'))) {
        return fail(tr("A folder name cannot contain a slash or begin with a dot."));
    }
    const QString path = m_rootPath + QLatin1Char('/') + trimmed;
    if (QFileInfo::exists(path)) {
        return fail(tr("The folder \"%1\" already exists.").arg(trimmed));
    }
    if (!QDir().mkpath(path)) {
        return fail(tr("The folder could not be created on disk."));
    }
    rescan();
    return true;
}

QString SoundLibrary::moveToTrash(int soundIndex)
{
    const Sound *sound = soundAt(soundIndex);
    if (!sound) {
        return {};
    }
    QString trashed;
    if (!QFile::moveToTrash(sound->path(), &trashed)) {
        return {};
    }
    rescan(); // remembers the settings under the old path before letting go
    save();
    return trashed;
}

bool SoundLibrary::putBack(const QString &trashed, const QString &path)
{
    if (trashed.isEmpty() || QFile::exists(path) || !QFile::rename(trashed, path)) {
        return false;
    }
    // The trash keeps a note about every file in it. Left behind, it would
    // show a file that is not there.
    const QFileInfo info(trashed);
    const QString note = info.dir().absoluteFilePath(QStringLiteral("../info/"))
                       + info.fileName() + QStringLiteral(".trashinfo");
    QFile::remove(note);
    rescan();
    return true;
}

QStringList SoundLibrary::takeNewcomers()
{
    const QStringList newcomers = m_newcomers;
    m_newcomers.clear();
    return newcomers;
}

Sound *SoundLibrary::soundAt(int index)
{
    return (index >= 0 && index < m_sounds.size()) ? &m_sounds[index] : nullptr;
}

const Sound *SoundLibrary::soundAt(int index) const
{
    return (index >= 0 && index < m_sounds.size()) ? &m_sounds.at(index) : nullptr;
}

int SoundLibrary::indexOfPath(const QString &path) const
{
    for (int i = 0; i < m_sounds.size(); ++i) {
        if (m_sounds.at(i).path() == path) {
            return i;
        }
    }
    return -1;
}

QStringList SoundLibrary::importFiles(const QStringList &paths, const QString &category)
{
    if (m_rootPath.isEmpty()) {
        return {};
    }

    QString targetDir = m_rootPath;
    if (!category.isEmpty()) {
        targetDir += QLatin1Char('/') + category;
        QDir().mkpath(targetDir);
    }

    QStringList imported;
    for (const QString &source : paths) {
        const QFileInfo info(source);
        if (!info.isFile() || !looksLikeAudio(info)) {
            continue;
        }

        QString target = targetDir + QLatin1Char('/') + info.fileName();

        // Do not overwrite what is already there: append a number, the
        // way a file manager does.
        if (QFile::exists(target)) {
            const QString base = info.suffix().isEmpty() ? info.fileName() : info.completeBaseName();
            const QString suffix = info.suffix().isEmpty()
                                 ? QString()
                                 : QLatin1Char('.') + info.suffix();
            int n = 2;
            do {
                target = QStringLiteral("%1/%2 (%3)%4")
                             .arg(targetDir, base, QString::number(n++), suffix);
            } while (QFile::exists(target));
        }

        if (QFile::copy(source, target)) {
            imported.append(target);
        }
    }

    if (!imported.isEmpty()) {
        rescan(imported);
    }
    return imported;
}

void SoundLibrary::reorderCategory(const QString &category, const QStringList &pathsInOrder)
{
    for (int position = 0; position < pathsInOrder.size(); ++position) {
        const int index = indexOfPath(pathsInOrder.at(position));
        if (index >= 0) {
            m_sounds[index].setOrder(position);
        }
    }

    // Re-sorted in place without rereading the folder: a rescan here
    // would cost a walk over the disk and make the list flicker for
    // nothing.
    sort();

    (void)category;
    saveSoon(); // the tile is on its way to its place right now
    Q_EMIT libraryChanged();
}

bool SoundLibrary::moveToCategory(int soundIndex, const QString &category, std::optional<int> place)
{
    const Sound *sound = soundAt(soundIndex);
    if (!sound || sound->category() == category || m_rootPath.isEmpty()) {
        return false;
    }

    QString targetDir = m_rootPath;
    if (!category.isEmpty()) {
        targetDir += QLatin1Char('/') + category;
        QDir().mkpath(targetDir);
    }

    const QFileInfo info(sound->path());
    const QString target = targetDir + QLatin1Char('/') + info.fileName();

    if (QFile::exists(target)) {
        return false; // do not overwrite someone else's file of the same name
    }

    // The settings move along with the file: cue points and volume are
    // keyed by path, and the path has just changed.
    const QJsonObject settings = sound->toJson();

    if (!QFile::rename(sound->path(), target)) {
        return false;
    }

    const QString oldPath = sound->path();
    m_savedSettings.remove(oldPath);
    QJsonObject moved = settings;
    // The new category has an order of its own — let it go to the end
    // rather than into someone else's place with its old number.
    moved.remove(QStringLiteral("order"));
    if (place && *place >= 0) {
        moved.insert(QStringLiteral("order"), *place);
    }
    m_savedSettings.insert(target, moved);

    rescanMoved({{oldPath, target}}, place ? QStringList() : QStringList{target});
    return true;
}

} // namespace sp
