#pragma once

#include "core/Sound.h"

#include <QFileSystemWatcher>
#include <QHash>
#include <QList>
#include <QObject>
#include <QStringList>
#include <QTimer>

namespace sp {

/// Библиотека звуков: что лежит в папке плюс всё, что ты про эти звуки
/// настроил (точки старта, громкость, горячая клавиша).
///
/// Настройки живут отдельным JSON-файлом и привязаны к пути файла, а сама
/// папка остаётся обычной папкой — можно кидать туда файлы как угодно,
/// хоть из файлового менеджера, приложение подхватит их само.
class SoundLibrary : public QObject {
    Q_OBJECT

public:
    explicit SoundLibrary(QObject *parent = nullptr);
    ~SoundLibrary() override;

    /// Пересканировать папку. Настройки существующих звуков сохраняются.
    void setRootPath(const QString &path);
    QString rootPath() const { return m_rootPath; }

    void rescan();

    const QList<Sound> &sounds() const { return m_sounds; }

    /// Категории = подпапки, плюс отдельный раздел для звуков, лежащих
    /// прямо в корне папки. Без него корневые звуки было бы видно только
    /// вместе со всеми остальными.
    QStringList categories() const;

    /// Как называется раздел корневой папки в интерфейсе. У самих звуков
    /// категория при этом остаётся пустой — это по-прежнему правда о том,
    /// где они лежат.
    static QString rootCategoryLabel();

    /// Есть ли вообще звуки в корне.
    bool hasRootSounds() const;

    Sound *soundAt(int index);
    const Sound *soundAt(int index) const;

    /// Индекс звука по пути файла, или −1.
    int indexOfPath(const QString &path) const;

    /// Добавить файлы, скопировав их в папку библиотеки.
    /// Возвращает пути тех, что удалось добавить.
    QStringList importFiles(const QStringList &paths, const QString &category);

    /// Запомнить новый порядок звуков внутри категории.
    /// Список — пути в том порядке, в каком они теперь должны идти.
    void reorderCategory(const QString &category, const QStringList &pathsInOrder);

    /// Перенести звук в другую категорию, то есть физически переложить
    /// файл в соответствующую подпапку. Пустая категория — корень.
    /// Возвращает false, если файл не удалось переместить.
    bool moveToCategory(int soundIndex, const QString &category);

    /// Переименовать звук. Файл на диске переименовывается тоже —
    /// библиотека и папка не должны расходиться.
    /// Возвращает false, если такое имя уже занято.
    /// Переименовывает звук вместе с файлом на диске.
    /// `newPath` заполняется тем, куда файл в итоге лёг: после успеха
    /// rescan() пересоздаёт объекты Sound, и прежний указатель трогать
    /// уже нельзя.
    bool renameSound(int soundIndex, const QString &newTitle, QString *error = nullptr,
                     QString *newPath = nullptr);

    /// Переименовать категорию, то есть подпапку на диске.
    /// Корневую переименовать нельзя.
    bool renameCategory(const QString &oldName, const QString &newName, QString *error = nullptr);

    /// Порядок вкладок, заданный пользователем. Категории, которых здесь
    /// нет, идут после перечисленных по алфавиту.
    void setCategoryOrder(const QStringList &order);
    QStringList categoryOrder() const { return m_categoryOrder; }

    /// Сохранить пользовательские настройки на диск.
    void save() const;

Q_SIGNALS:
    /// Список изменился целиком — интерфейсу надо перестроить модель.
    void libraryChanged();
    /// Изменился один звук (точки старта, громкость, длительность).
    void soundChanged(int index);

private:
    void load();
    void scanDirectory(const QString &dir, const QString &category);
    void applySavedSettings();
    QString settingsFilePath() const;

    QString      m_rootPath;
    QList<Sound> m_sounds;

    /// Настройки по пути файла. Держим и для исчезнувших файлов: если
    /// звук временно убрали из папки и вернули, точки старта не потеряются.
    QHash<QString, QJsonObject> m_savedSettings;

    /// Подпапки, как они лежат на диске — включая пустые.
    /// Категории берутся отсюда, а не из того, у каких звуков какая
    /// категория проставлена: иначе только что созданная в проводнике
    /// папка не появлялась бы, пока в неё что-нибудь не положишь.
    QStringList m_folders;
    QStringList m_categoryOrder;

    QFileSystemWatcher m_watcher;
    QTimer             m_rescanTimer;
};

} // namespace sp
