#pragma once

#include <QList>
#include <QObject>
#include <QString>

class QNetworkAccessManager;
class QNetworkReply;

namespace sp {

/// Каталог звуков Myinstants.
///
/// Своего каталога у Pipecast нет и не предвидится: он означал бы сервер,
/// деньги и модерацию. Зато у Myinstants есть официальный интерфейс,
/// который сам себя описывает по адресу /api/v1/ — это не разбор чужих
/// страниц, а документированный способ обращения, поэтому он не сломается
/// от каждой их правки вёрстки.
///
/// Что этот интерфейс УМЕЕТ: поиск по названию и номер страницы.
/// Чего он НЕ умеет, хотя на сайте это есть: сортировки, разделы и теги
/// как фильтр. Параметры sort, ordering, category и tags он молча
/// проглатывает и отдаёт ту же выдачу — проверено, результат не менялся.
/// Поэтому городить их у себя было бы обманом.
///
/// Размер страницы у них жёстко десять записей, и попросить больше нельзя
/// (page_size, limit, per_page — все игнорируются). Десять на окно —
/// это полупустой список, поэтому одна НАША страница склеивается из
/// нескольких ихних.
///
/// Никаких таймеров и опросов: запрос уходит по действию человека, ответ
/// приходит событием.
class SoundCatalog : public QObject {
    Q_OBJECT

public:
    /// Сколько их страниц идёт в одну нашу.
    static constexpr int kChunksPerPage = 5;
    /// Сколько находок получается на нашей странице.
    static constexpr int kPageSize = 10 * kChunksPerPage;

    /// Потолок выдачи. Измерено: любой широкий запрос («meme», «sound»,
    /// «the», «a») и пустой запрос дают ровно 1800, сколько бы на сайте
    /// ни лежало на самом деле. Значит это НЕ количество, а обрезка, и
    /// выдавать её за итог поиска нельзя.
    static constexpr int kResultCap = 1800;

    /// Одна находка.
    struct Entry {
        QString name;        ///< как называется
        QString soundUrl;    ///< прямая ссылка на mp3
        QString description; ///< бывает пустым
        QString tags;        ///< бывают пустыми
        QString color;       ///< «FF0000», цвет кнопки на их сайте
        QString slug;        ///< для ссылки на страницу звука в каталоге
        QString imageUrl;    ///< есть примерно у одной записи из десяти
    };

    /// Ссылка на страницу этого звука в каталоге.
    static QString pageUrlFor(const Entry &entry);

    explicit SoundCatalog(QObject *parent = nullptr);

    /// Искать по названию. Пустой запрос отдаёт то, что каталог показывает
    /// на главной. Всегда открывает первую страницу.
    void search(const QString &query);

    /// Перейти на страницу, считая с единицы.
    void openPage(int page);

    int currentPage() const { return m_page; }
    int pageCount() const { return m_pageCount; }
    /// Сколько всего нашлось. Показывать обязательно: без этой цифры
    /// непонятно, сузил запрос выдачу или каталог отдал всё подряд, —
    /// а по числу страниц это неотличимо.
    int totalFound() const { return m_total; }
    /// Упёрлись ли в потолок — тогда число находок ничего не значит.
    bool isCapped() const { return m_total >= kResultCap; }
    bool isBusy() const { return m_pending > 0; }

    /// Скачать звук в указанную папку. Имя файла делается из названия.
    void download(const Entry &entry, const QString &targetDir);

    /// Скачать во временный файл, чтобы послушать до добавления.
    void fetchForPreview(const Entry &entry);

    /// Забрать картинку записи. Ответ придёт сигналом imageReady().
    /// Картинки есть далеко не у всех, поэтому запрашиваются точечно,
    /// а не пачкой на всю страницу.
    void fetchImage(const QString &url);

    /// Превратить название в пригодное имя файла.
    static QString fileNameFor(const QString &name, const QString &sourceUrl);

Q_SIGNALS:
    /// Пришла страница целиком, склеенная из нескольких запросов.
    void results(const QList<Entry> &entries, int page, int pageCount);
    void failed(const QString &reason);

    void downloaded(const QString &path);
    void previewReady(const QString &path);
    void imageReady(const QString &url, const QByteArray &data);
    void downloadFailed(const QString &reason);

private:
    void fetchPage();
    void handleChunk(QNetworkReply *reply, int slot);
    void finishPageIfReady();
    void abortPending();

    QNetworkAccessManager *m_network = nullptr;

    QString m_query;
    int     m_page      = 1;
    int     m_pageCount = 1;

    /// Куски будущей страницы. Держим по местам, а не в порядке ответов:
    /// запросы уходят разом и возвращаются вразнобой, а список должен
    /// остаться в том порядке, в каком его отдаёт каталог.
    QList<QList<Entry>>   m_slots;
    QList<QNetworkReply *> m_replies;
    int m_pending = 0;
    /// Общее число записей берём из первого же ответа: у всех кусков оно
    /// одинаковое.
    int m_total = 0;
};

} // namespace sp
