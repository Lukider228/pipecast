#include "net/SoundCatalog.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>

namespace sp {
namespace {

constexpr const char *kApiList = "https://www.myinstants.com/api/v1/instants/";

/// Больше двадцати мегабайт в каталоге мемных звуков не бывает: типичный
/// файл — двадцать килобайт. Потолок стоит на случай, если по ссылке
/// окажется что-то совсем другое, а не чтобы кого-то ограничить.
constexpr qint64 kMaxBytes = 20 * 1024 * 1024;

QNetworkRequest makeRequest(const QUrl &url)
{
    QNetworkRequest request(url);
    // Представляемся честно: по имени видно, кто пришёл, и при желании
    // нас можно отличить от браузера в их логах.
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("Pipecast/0.1 (+https://github.com/Lukider228/pipecast)"));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    return request;
}

} // namespace

SoundCatalog::SoundCatalog(QObject *parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
{
}

void SoundCatalog::search(const QString &query)
{
    m_query = query.trimmed();
    m_page = 1;
    m_total = 0;
    fetchPage();
}

void SoundCatalog::openPage(int page)
{
    m_page = qBound(1, page, qMax(1, m_pageCount));
    fetchPage();
}

void SoundCatalog::abortPending()
{
    for (QNetworkReply *reply : m_replies) {
        if (reply) {
            reply->abort();
            reply->deleteLater();
        }
    }
    m_replies.clear();
    m_slots.clear();
    m_pending = 0;
}

void SoundCatalog::fetchPage()
{
    // Прошлую страницу бросаем: пока человек печатает или листает, ответы
    // возвращаются не в том порядке, в каком уходили, и без отмены в
    // списке оказывалась выдача по позапрошлому нажатию.
    abortPending();

    m_slots.resize(kChunksPerPage);
    m_replies.resize(kChunksPerPage);
    m_pending = kChunksPerPage;

    for (int slot = 0; slot < kChunksPerPage; ++slot) {
        // Фигурные скобки, а не круглые: с круглыми это объявление функции,
        // а не переменной — компилятор читает их именно так.
        QUrl url{QString::fromLatin1(kApiList)};
        QUrlQuery params;
        if (!m_query.isEmpty()) {
            // Именно name: search, q, sort, category и tags этот интерфейс
            // молча игнорирует и отдаёт всё подряд — проверено.
            params.addQueryItem(QStringLiteral("name"), m_query);
        }
        params.addQueryItem(QStringLiteral("page"),
                            QString::number((m_page - 1) * kChunksPerPage + slot + 1));
        url.setQuery(params);

        QNetworkReply *reply = m_network->get(makeRequest(url));
        m_replies[slot] = reply;
        connect(reply, &QNetworkReply::finished, this, [this, reply, slot] {
            handleChunk(reply, slot);
        });
    }
}

void SoundCatalog::handleChunk(QNetworkReply *reply, int slot)
{
    // Кусок мог прийти уже после того, как страницу сменили: тогда его
    // место занято другим запросом, и результат нам не нужен.
    if (slot >= m_replies.size() || m_replies.at(slot) != reply) {
        reply->deleteLater();
        return;
    }

    m_replies[slot] = nullptr;
    reply->deleteLater();
    --m_pending;

    if (reply->error() == QNetworkReply::OperationCanceledError) {
        return; // отменили сами, это не поломка
    }

    if (reply->error() != QNetworkReply::NoError) {
        // Одна недоехавшая страница из пяти — не повод хоронить всю
        // выдачу: показываем то, что пришло. Ругаемся, только если не
        // пришло вообще ничего.
        if (m_pending == 0) {
            finishPageIfReady();
        }
        return;
    }

    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(reply->readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (m_pending == 0) {
            finishPageIfReady();
        }
        return;
    }

    const QJsonObject root = document.object();
    if (m_total == 0) {
        m_total = root.value(QStringLiteral("count")).toInt();
    }

    QList<Entry> entries;
    for (const QJsonValue &value : root.value(QStringLiteral("results")).toArray()) {
        const QJsonObject object = value.toObject();

        Entry entry;
        entry.name        = object.value(QStringLiteral("name")).toString().trimmed();
        entry.soundUrl    = object.value(QStringLiteral("sound")).toString();
        entry.description = object.value(QStringLiteral("description")).toString().trimmed();
        entry.tags        = object.value(QStringLiteral("tags")).toString().trimmed();
        entry.color       = object.value(QStringLiteral("color")).toString().trimmed();
        entry.slug        = object.value(QStringLiteral("slug")).toString().trimmed();
        entry.imageUrl    = object.value(QStringLiteral("image")).toString().trimmed();
        // В JSON отсутствие картинки приезжает словом «None», а не пустотой.
        if (entry.imageUrl == QLatin1String("None")) {
            entry.imageUrl.clear();
        }

        // Запись без ссылки на звук бесполезна: показать её значит
        // предложить нажать на то, что ничего не сделает.
        if (!entry.name.isEmpty() && entry.soundUrl.startsWith(QLatin1String("http"))) {
            entries.append(entry);
        }
    }
    m_slots[slot] = entries;

    finishPageIfReady();
}

void SoundCatalog::finishPageIfReady()
{
    if (m_pending > 0) {
        return;
    }

    QList<Entry> page;
    for (const QList<Entry> &chunk : m_slots) {
        page.append(chunk);
    }

    m_pageCount = m_total > 0 ? (m_total + kPageSize - 1) / kPageSize : 1;

    if (page.isEmpty() && m_total == 0) {
        Q_EMIT failed(tr("Каталог не ответил."));
        return;
    }

    Q_EMIT results(page, m_page, m_pageCount);
}

QString SoundCatalog::pageUrlFor(const Entry &entry)
{
    if (entry.slug.isEmpty()) {
        return {};
    }
    return QStringLiteral("https://www.myinstants.com/instant/%1/").arg(entry.slug);
}

void SoundCatalog::fetchImage(const QString &url)
{
    if (url.isEmpty()) {
        return;
    }

    QNetworkReply *reply = m_network->get(makeRequest(QUrl(url)));
    connect(reply, &QNetworkReply::finished, this, [this, reply, url] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            return; // картинка украшение, из-за неё шуметь незачем
        }
        const QByteArray body = reply->readAll();
        if (!body.isEmpty() && body.size() <= kMaxBytes) {
            Q_EMIT imageReady(url, body);
        }
    });
}

QString SoundCatalog::fileNameFor(const QString &name, const QString &sourceUrl)
{
    QString base = name;

    // Всё, что ломает пути или мешает в файловом менеджере. Кириллицу и
    // пробелы оставляем: имена звуков у нас и так на любом языке.
    static const QString forbidden = QStringLiteral("/\\:*?\"<>|");
    for (const QChar &bad : forbidden) {
        base.replace(bad, QLatin1Char('_'));
    }
    base = base.simplified();

    // Точка в начале спрятала бы файл, а пустое имя не имя вовсе.
    while (base.startsWith(QLatin1Char('.'))) {
        base.remove(0, 1);
    }
    if (base.isEmpty()) {
        base = QStringLiteral("sound");
    }
    base.truncate(80);

    QString suffix = QFileInfo(QUrl(sourceUrl).path()).suffix().toLower();
    if (suffix.isEmpty() || suffix.size() > 5) {
        suffix = QStringLiteral("mp3");
    }

    return base + QLatin1Char('.') + suffix;
}

void SoundCatalog::download(const Entry &entry, const QString &targetDir)
{
    QDir().mkpath(targetDir);

    QString path = QDir(targetDir).filePath(fileNameFor(entry.name, entry.soundUrl));

    // Не затираем чужое: если такое имя уже есть, дописываем номер.
    // Иначе второй «BRUH» молча съел бы первый.
    if (QFile::exists(path)) {
        const QFileInfo info(path);
        for (int n = 2; n < 1000; ++n) {
            const QString candidate = QDir(targetDir).filePath(
                QStringLiteral("%1 (%2).%3").arg(info.completeBaseName())
                                            .arg(n).arg(info.suffix()));
            if (!QFile::exists(candidate)) {
                path = candidate;
                break;
            }
        }
    }

    QNetworkReply *reply = m_network->get(makeRequest(QUrl(entry.soundUrl)));
    connect(reply, &QNetworkReply::finished, this, [this, reply, path] {
        reply->deleteLater();

        if (reply->error() != QNetworkReply::NoError) {
            Q_EMIT downloadFailed(reply->errorString());
            return;
        }

        const QByteArray body = reply->readAll();
        if (body.isEmpty() || body.size() > kMaxBytes) {
            Q_EMIT downloadFailed(tr("По ссылке пришло не то, что ожидалось."));
            return;
        }

        QFile file(path);
        if (!file.open(QIODevice::WriteOnly)) {
            Q_EMIT downloadFailed(tr("Не удалось записать файл: %1").arg(path));
            return;
        }
        file.write(body);
        file.close();

        Q_EMIT downloaded(path);
    });
}

void SoundCatalog::fetchForPreview(const Entry &entry)
{
    // В рантайм-каталог, а не в папку со звуками: прослушанное и не
    // добавленное не должно оседать в коллекции.
    QString base = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (base.isEmpty()) {
        base = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    }
    const QString dir = base + QStringLiteral("/pipecast-catalog");
    QDir().mkpath(dir);

    const QString path = QDir(dir).filePath(fileNameFor(entry.name, entry.soundUrl));

    // Уже качали — играем то, что лежит, второй раз не ходим в сеть.
    if (QFile::exists(path)) {
        Q_EMIT previewReady(path);
        return;
    }

    QNetworkReply *reply = m_network->get(makeRequest(QUrl(entry.soundUrl)));
    connect(reply, &QNetworkReply::finished, this, [this, reply, path] {
        reply->deleteLater();

        if (reply->error() != QNetworkReply::NoError) {
            Q_EMIT downloadFailed(reply->errorString());
            return;
        }

        const QByteArray body = reply->readAll();
        if (body.isEmpty() || body.size() > kMaxBytes) {
            Q_EMIT downloadFailed(tr("По ссылке пришло не то, что ожидалось."));
            return;
        }

        QFile file(path);
        if (!file.open(QIODevice::WriteOnly)) {
            Q_EMIT downloadFailed(tr("Не удалось записать временный файл."));
            return;
        }
        file.write(body);
        file.close();

        Q_EMIT previewReady(path);
    });
}

} // namespace sp
