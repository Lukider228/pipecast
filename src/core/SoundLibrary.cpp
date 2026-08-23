#include "core/SoundLibrary.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeDatabase>
#include <QStandardPaths>

#include <algorithm>

namespace sp {
namespace {

/// Расширения, по которым сразу видно, что это звук. Список не
/// исчерпывающий — файлы без расширения и с незнакомым проверяются
/// по содержимому.
const QStringList kAudioSuffixes = {
    QStringLiteral("mp3"),  QStringLiteral("wav"),  QStringLiteral("ogg"),
    QStringLiteral("opus"), QStringLiteral("flac"), QStringLiteral("m4a"),
    QStringLiteral("aac"),  QStringLiteral("wma"),  QStringLiteral("aiff"),
    QStringLiteral("mp4"),  QStringLiteral("webm"), QStringLiteral("mkv"),
};

/// Похож ли файл на звук.
///
/// В папке со звуками может лежать файл вообще без расширения —
/// такие файлы опознаём по содержимому, иначе они бы просто пропали
/// из списка.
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
        || name.startsWith(QStringLiteral("video/")); // из видео берём дорожку
}

} // namespace

SoundLibrary::SoundLibrary(QObject *parent)
    : QObject(parent)
{
    load();

    // Файлы часто появляются пачкой (распаковал архив, скопировал папку).
    // Пересканируем не на каждое событие, а один раз, когда всё утихло.
    m_rescanTimer.setSingleShot(true);
    m_rescanTimer.setInterval(400);
    connect(&m_rescanTimer, &QTimer::timeout, this, &SoundLibrary::rescan);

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

    // Сначала кладём то, что помним про отсутствующие сейчас файлы,
    // потом перекрываем актуальным состоянием.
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

    // Пишем через временный файл: если процесс умрёт в момент записи,
    // старые настройки останутся целыми, а не превратятся в обрубок.
    const QString path = settingsFilePath();
    QFile tmp(path + QStringLiteral(".tmp"));
    if (!tmp.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        return;
    }
    tmp.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    tmp.flush();
    tmp.close();

    QFile::remove(path);
    QFile::rename(path + QStringLiteral(".tmp"), path);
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
}

void SoundLibrary::rescan()
{
    // Запоминаем текущее состояние, чтобы пересканирование не сбросило
    // только что расставленные точки старта.
    for (const Sound &sound : m_sounds) {
        m_savedSettings.insert(sound.path(), sound.toJson());
    }

    m_sounds.clear();
    m_folders.clear();

    if (m_rootPath.isEmpty() || !QFileInfo(m_rootPath).isDir()) {
        Q_EMIT libraryChanged();
        return;
    }

    scanDirectory(m_rootPath, QString());

    // Настройки применяем до сортировки: порядок, расставленный
    // перетаскиванием, хранится именно в них.
    applySavedSettings();

    std::sort(m_sounds.begin(), m_sounds.end(), [](const Sound &a, const Sound &b) {
        if (a.category() != b.category()) {
            // Звуки из корня папки идут первыми, дальше подпапки по алфавиту.
            if (a.category().isEmpty()) {
                return true;
            }
            if (b.category().isEmpty()) {
                return false;
            }
            return a.category().localeAwareCompare(b.category()) < 0;
        }

        // Расставленные вручную идут в своём порядке и раньше остальных;
        // всё, чего пользователь не трогал, — по алфавиту следом.
        const bool aManual = a.order() >= 0;
        const bool bManual = b.order() >= 0;
        if (aManual != bManual) {
            return aManual;
        }
        if (aManual && a.order() != b.order()) {
            return a.order() < b.order();
        }
        return a.title().localeAwareCompare(b.title()) < 0;
    });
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
            // Имя подпапки становится категорией; вложенные подпапки
            // сливаются в категорию верхнего уровня, чтобы список
            // не превращался в дерево ради дерева.
            const QString sub = category.isEmpty() ? info.fileName() : category;

            // Папку запоминаем сразу, ещё до того как узнаем, есть ли
            // в ней звуки: пустая категория тоже должна быть видна,
            // иначе в неё нечем перетащить первый звук.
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

void SoundLibrary::applySavedSettings()
{
    for (Sound &sound : m_sounds) {
        const auto it = m_savedSettings.constFind(sound.path());
        if (it != m_savedSettings.constEnd()) {
            sound.applyJson(*it);
        }
    }
}

QString SoundLibrary::rootCategoryLabel()
{
    return tr("Основная папка");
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
    // Источник правды — папки на диске, а не проставленные категории.
    // Так всё, что ты делаешь в проводнике, сразу видно в приложении:
    // создал папку — появилась вкладка, удалил — исчезла.
    QStringList result = m_folders;
    result.sort();

    // Порядок, расставленный пользователем, важнее алфавита. Категории,
    // которых он не трогал, идут следом — иначе новая подпапка пропала бы
    // из виду до тех пор, пока её не переставят вручную.
    if (!m_categoryOrder.isEmpty()) {
        QStringList ordered;
        for (const QString &category : m_categoryOrder) {
            if (result.removeAll(category) > 0) {
                ordered.append(category);
            }
        }
        ordered.append(result);
        result = ordered;
    }

    // Корневая папка идёт первой всегда: это не подпапка, а «всё
    // остальное», и её место в начале списка.
    result.prepend(rootCategoryLabel());
    return result;
}

void SoundLibrary::setCategoryOrder(const QStringList &order)
{
    if (m_categoryOrder == order) {
        return;
    }
    m_categoryOrder = order;
    Q_EMIT libraryChanged();
}

bool SoundLibrary::renameSound(int soundIndex, const QString &newTitle, QString *error,
                               QString *newPath)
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
        if (newPath) {
            *newPath = sound->path();
        }
        return true;
    }
    if (trimmed.contains(QLatin1Char('/'))) {
        return fail(tr("В имени файла не может быть косой черты."));
    }

    const QFileInfo info(sound->path());

    // Расширение сохраняем: оно часть файла, а не имени звука, и терять
    // его при переименовании нельзя.
    const QString suffix = info.suffix().isEmpty() ? QString()
                                                   : QLatin1Char('.') + info.suffix();
    const QString target = info.absolutePath() + QLatin1Char('/') + trimmed + suffix;

    if (QFile::exists(target)) {
        return fail(tr("Файл с таким именем уже есть в этой папке."));
    }
    if (!QFile::rename(sound->path(), target)) {
        return fail(tr("Не удалось переименовать файл."));
    }

    // Настройки привязаны к пути, а путь только что изменился.
    QJsonObject settings = sound->toJson();
    settings.remove(QStringLiteral("title"));
    m_savedSettings.remove(sound->path());
    m_savedSettings.insert(target, settings);

    if (newPath) {
        *newPath = target;
    }

    rescan();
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
        return fail(tr("В имени папки не может быть косой черты."));
    }
    if (m_rootPath.isEmpty()) {
        return false;
    }

    const QString oldPath = m_rootPath + QLatin1Char('/') + oldName;
    const QString newPath = m_rootPath + QLatin1Char('/') + trimmed;

    if (QFileInfo::exists(newPath)) {
        return fail(tr("Папка «%1» уже существует.").arg(trimmed));
    }
    if (!QDir().rename(oldPath, newPath)) {
        return fail(tr("Не удалось переименовать папку на диске."));
    }

    // Переносим настройки всех звуков этой категории на новые пути.
    const QStringList keys = m_savedSettings.keys();
    for (const QString &key : keys) {
        if (key.startsWith(oldPath + QLatin1Char('/'))) {
            QString moved = key;
            moved.replace(0, oldPath.size(), newPath);
            m_savedSettings.insert(moved, m_savedSettings.take(key));
        }
    }

    // И в порядке вкладок тоже — иначе категория уехала бы в конец.
    const int position = m_categoryOrder.indexOf(oldName);
    if (position >= 0) {
        m_categoryOrder[position] = trimmed;
    }

    rescan();
    return true;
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

        // Не затираем то, что уже лежит: дописываем номер, как это делает
        // файловый менеджер.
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
        rescan();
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

    // Пересортировываем на месте, не перечитывая папку: пересканирование
    // здесь стоило бы обхода диска и мигания списка на ровном месте.
    std::sort(m_sounds.begin(), m_sounds.end(), [](const Sound &a, const Sound &b) {
        if (a.category() != b.category()) {
            if (a.category().isEmpty()) {
                return true;
            }
            if (b.category().isEmpty()) {
                return false;
            }
            return a.category().localeAwareCompare(b.category()) < 0;
        }
        const bool aManual = a.order() >= 0;
        const bool bManual = b.order() >= 0;
        if (aManual != bManual) {
            return aManual;
        }
        if (aManual && a.order() != b.order()) {
            return a.order() < b.order();
        }
        return a.title().localeAwareCompare(b.title()) < 0;
    });

    (void)category;
    save();
    Q_EMIT libraryChanged();
}

bool SoundLibrary::moveToCategory(int soundIndex, const QString &category)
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
        return false; // не затираем чужой файл с тем же именем
    }

    // Переносим настройки вместе с файлом: точки старта и громкость
    // привязаны к пути, а путь только что изменился.
    const QJsonObject settings = sound->toJson();

    if (!QFile::rename(sound->path(), target)) {
        return false;
    }

    m_savedSettings.remove(sound->path());
    QJsonObject moved = settings;
    // В новой категории свой порядок — пусть встанет в конец, а не
    // на чужое место с прежним номером.
    moved.remove(QStringLiteral("order"));
    m_savedSettings.insert(target, moved);

    rescan();
    return true;
}

} // namespace sp
