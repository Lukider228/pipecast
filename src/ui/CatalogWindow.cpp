#include "ui/CatalogWindow.h"

#include "audio/AudioEngine.h"
#include "audio/DecodeManager.h"
#include "core/Settings.h"
#include "core/SoundLibrary.h"
#include "ui/HelpButton.h"
#include "ui/Theme.h"
#include "ui/TimeFormat.h"

#include <QCloseEvent>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QMouseEvent>
#include <QPainterPath>
#include <QPixmap>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <functional>

namespace sp {
namespace {

/// Строка списка. Нажимается вся целиком, а не только кнопка: попадать
/// мышью в маленький треугольник десять раз подряд — лишняя работа.
///
/// Без Q_OBJECT намеренно: сигналы здесь не нужны, хватает обычной
/// функции обратного вызова, а без макроса не нужен и moc.
class CatalogRow : public QWidget {
public:
    explicit CatalogRow(QWidget *parent) : QWidget(parent)
    {
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::PointingHandCursor);
    }

    std::function<void()> onClick;
    std::function<void()> onRightClick;

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        if (m_hovered) {
            QColor fill = Theme::accent();
            fill.setAlphaF(0.18f);

            QPainterPath shape;
            shape.addRoundedRect(rect().adjusted(0, 0, -1, -1), 6, 6);
            painter.fillPath(shape, fill);
        }

    }

    void enterEvent(QEnterEvent *) override { m_hovered = true; update(); }
    void leaveEvent(QEvent *) override      { m_hovered = false; update(); }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && onClick) {
            onClick();
        } else if (event->button() == Qt::RightButton && onRightClick) {
            onRightClick();
        }
    }

private:
    bool m_hovered = false;
};

/// Подпись, которая умеет ужиматься.
///
/// Обычная QLabel требует себе столько места, сколько нужно её тексту, и
/// раздвигает строку. У находок в каталоге теги бывают длиной в строку
/// («outro song meme tiktok tik tok memes music discord xbox playstations
/// games»), и от этого кнопки справа уезжали за край окна.
///
/// Здесь текст обрезается многоточием по фактической ширине, а сама
/// подпись согласна быть любой: размер диктует строка, а не текст.
class ElidedLabel : public QLabel {
public:
    ElidedLabel(const QString &text, QWidget *parent)
        : QLabel(parent)
        , m_full(text)
    {
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setMinimumWidth(0);
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QLabel::resizeEvent(event);
        QLabel::setText(fontMetrics().elidedText(m_full, Qt::ElideRight, width()));
    }

private:
    QString m_full;
};

/// Значок находки. Есть у каждой строки, и это главное: раньше картинка
/// была у одной записи из десяти, и список выглядел рваным — часть строк
/// с отступом, часть без.
///
/// Где картинки нет, рисуем цветной квадрат с первой буквой. Цвет берётся
/// тот самый, которым звук окрашен в каталоге, — данные у нас уже есть,
/// а список перестаёт быть колонкой одинакового текста.
class Avatar : public QWidget {
public:
    Avatar(const QString &name, const QColor &color, QWidget *parent)
        : QWidget(parent)
        , m_letter(name.isEmpty() ? QStringLiteral("?") : name.left(1).toUpper())
        , m_color(color.isValid() ? color : Theme::accent())
    {
        setFixedSize(34, 34);
    }

    void setImage(const QPixmap &pixmap) { m_image = pixmap; update(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        QPainterPath shape;
        shape.addRoundedRect(rect().adjusted(0, 0, -1, -1), 8, 8);

        if (!m_image.isNull()) {
            painter.setClipPath(shape);
            painter.drawPixmap(rect(), m_image);
            return;
        }

        // Заливка приглушённая, буква в полную силу: чужие цвета бывают
        // и почти чёрными, и кислотными, а читаться должно любое.
        QColor fill = m_color;
        fill.setAlphaF(0.22f);
        painter.fillPath(shape, fill);

        QFont bold = font();
        bold.setBold(true);
        bold.setPointSizeF(bold.pointSizeF() * 1.1);
        painter.setFont(bold);

        QColor letter = m_color;
        if (letter.lightness() < 90) {
            letter = letter.lighter(220); // почти чёрный на тёмном не виден
        }
        painter.setPen(letter);
        painter.drawText(rect(), Qt::AlignCenter, m_letter);
    }

private:
    QString m_letter;
    QColor  m_color;
    QPixmap m_image;
};

/// Полоса воспроизведения под названием: видно, сколько звук идёт, где
/// он сейчас, и можно ткнуть в любое место, чтобы перемотать.
///
/// Своя, а не QSlider: ползунок под мышью выглядит как то, что надо
/// тащить, а здесь нужно одно нажатие. Плюс на полосе пишется время, а
/// в ползунок его не вставить.
class PreviewBar : public QWidget {
public:
    explicit PreviewBar(QWidget *parent) : QWidget(parent)
    {
        setFixedHeight(14);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    /// Доля от нуля до единицы — куда докатился звук.
    std::function<void(double)> onSeek;

    void setProgress(qint64 positionMs, qint64 durationMs)
    {
        m_position = positionMs;
        m_duration = durationMs;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);

        QFont small = font();
        small.setPointSizeF(small.pointSizeF() * 0.8);
        painter.setFont(small);

        // Время сначала МЕРЯЕМ и отводим ему место, и только потом рисуем
        // дорожку в оставшемся. Раньше дорожка шла во всю ширину, а время
        // писалось поверх — цифры сливались с полосой и не читались.
        const QString label = m_duration > 0
            ? QStringLiteral("%1 / %2").arg(formatPosition(m_position), formatDuration(m_duration))
            : QString();
        const int labelWidth = label.isEmpty()
            ? 0 : QFontMetrics(small).horizontalAdvance(label) + 8;

        const QRectF track(0, height() / 2.0 - 2,
                           qMax(0, width() - labelWidth), 4);

        QPainterPath trackPath;
        trackPath.addRoundedRect(track, 2, 2);
        painter.fillPath(trackPath, QColor(128, 128, 128, 90));

        if (m_duration > 0 && track.width() > 0) {
            const double part = qBound(0.0, double(m_position) / double(m_duration), 1.0);
            QPainterPath donePath;
            donePath.addRoundedRect(QRectF(track.left(), track.top(),
                                           track.width() * part, track.height()), 2, 2);
            painter.fillPath(donePath, Theme::accent());
        }

        if (!label.isEmpty()) {
            QColor text = palette().color(QPalette::Text);
            text.setAlphaF(0.7f);
            painter.setPen(text);
            painter.drawText(rect(), Qt::AlignRight | Qt::AlignVCenter, label);
        }
    }

    /// Ширина дорожки без места под время — по ней считается перемотка.
    int trackWidth() const
    {
        QFont small = font();
        small.setPointSizeF(small.pointSizeF() * 0.8);
        const QString label = m_duration > 0
            ? QStringLiteral("%1 / %2").arg(formatPosition(m_position), formatDuration(m_duration))
            : QString();
        const int labelWidth = label.isEmpty()
            ? 0 : QFontMetrics(small).horizontalAdvance(label) + 8;
        return qMax(1, width() - labelWidth);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        // Считаем от ширины ДОРОЖКИ, а не всего виджета: иначе нажатие у
        // правого края попадало бы не туда, куда показывает полоса.
        if (onSeek) {
            onSeek(qBound(0.0, double(event->position().x()) / trackWidth(), 1.0));
        }
        event->accept();
    }

    /// Нажатие не должно доходить до строки: иначе перемотка заодно
    /// останавливала бы звук, ради которого её и крутят.
    void mouseReleaseEvent(QMouseEvent *event) override { event->accept(); }

private:
    qint64 m_position = 0;
    qint64 m_duration = 0;
};

} // namespace

CatalogWindow::CatalogWindow(Settings *settings, SoundLibrary *library, AudioEngine *engine,
                             DecodeManager *decoder, QWidget *parent)
    : QWidget(parent, Qt::Window)
    , m_catalog(new SoundCatalog(this))
    , m_settings(settings)
    , m_library(library)
    , m_engine(engine)
    , m_decoder(decoder)
{
    setWindowTitle(tr("Каталог звуков — Pipecast"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("pipecast")));
    resize(560, 640);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(8);

    // --- поиск -------------------------------------------------------------
    auto *searchRow = new QHBoxLayout;

    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(tr("Найти звук…"));
    m_search->setClearButtonEnabled(true);
    connect(m_search, &QLineEdit::returnPressed, this, &CatalogWindow::runSearch);

    auto *go = new QPushButton(tr("Искать"), this);
    connect(go, &QPushButton::clicked, this, &CatalogWindow::runSearch);

    searchRow->addWidget(m_search, 1);
    searchRow->addWidget(go);
    searchRow->addWidget(helpButton(
        tr("Звуки берутся из открытого каталога Myinstants.\n\n"
           "Нажатие на строку слушает находку — только в наушники. "
           "В микрофон не уходит ничего, пока звук не добавлен и не нажат "
           "в самом саундпаде. Повторное нажатие останавливает.\n\n"
           "Правая кнопка по строке открывает страницу звука в каталоге.\n\n"
           "Каталог отдаёт не больше 1800 записей разом и не сообщает, "
           "сколько там на самом деле. Поиск по названию добирается и до "
           "того, чего нет в общем списке, — и понимает русский."), this));
    root->addLayout(searchRow);

    // --- громкость прослушивания -------------------------------------------
    //
    // Одна на всё окно, а не на каждый звук: здесь их слушают мельком,
    // подряд, и настраивать каждый отдельно незачем. Мемные записи
    // выкручены при сведении до предела, поэтому по умолчанию тише единицы.
    auto *volumeRow = new QHBoxLayout;
    volumeRow->addWidget(new QLabel(tr("Громкость прослушивания"), this));

    m_volume = new QSlider(Qt::Horizontal, this);
    m_volume->setRange(0, 150);
    m_volume->setValue(m_settings->catalogVolume());

    m_volumeValue = new QLabel(this);
    m_volumeValue->setMinimumWidth(46);
    m_volumeValue->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_volumeValue->setText(QStringLiteral("%1 %").arg(m_volume->value()));

    connect(m_volume, &QSlider::valueChanged, this, [this](int value) {
        m_settings->setCatalogVolume(value);
        m_volumeValue->setText(QStringLiteral("%1 %").arg(value));
        // Подхватываем на лету: подкрутил во время звучания — слышно сразу,
        // перезапускать прослушивание не надо.
        if (m_previewVoice != 0) {
            m_engine->setVoiceGain(m_previewVoice, previewGain());
        }
    });

    volumeRow->addWidget(m_volume, 1);
    volumeRow->addWidget(m_volumeValue);
    root->addLayout(volumeRow);

    // Ровно одна строка, всегда. Раньше здесь переносился текст, и при
    // смене подписи на короткую «Слушаю…» строка схлопывалась с двух до
    // одной — а вместе с ней подпрыгивал весь список под курсором.
    m_status = new QLabel(this);
    m_status->setWordWrap(false);
    m_status->setEnabled(false);
    m_status->setTextFormat(Qt::PlainText);
    m_status->setFixedHeight(m_status->fontMetrics().height());
    root->addWidget(m_status);

    // --- список находок ----------------------------------------------------
    m_list = new QWidget(this);
    m_listLayout = new QVBoxLayout(m_list);
    m_listLayout->setContentsMargins(0, 0, 0, 0);
    m_listLayout->setSpacing(1);
    m_listLayout->addStretch(1);

    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setWidget(m_list);
    root->addWidget(m_scroll, 1);

    root->addWidget(buildPager());

    // --- связи с каталогом -------------------------------------------------
    connect(m_catalog, &SoundCatalog::results, this, &CatalogWindow::showResults);
    connect(m_catalog, &SoundCatalog::failed, this, [this](const QString &reason) {
        setStatus(tr("Каталог не ответил: %1").arg(reason));
    });
    connect(m_catalog, &SoundCatalog::downloadFailed, this, [this](const QString &reason) {
        setStatus(tr("Не получилось: %1").arg(reason));
        m_playingUrl.clear();
        updatePlayButtons();
    });

    connect(m_catalog, &SoundCatalog::downloaded, this, [this](const QString &path) {
        // Библиотека следит за папками сама, но ждать её обхода незачем —
        // плитка должна появиться сразу после нажатия.
        m_library->rescan();
        setStatus(tr("Добавлено: %1").arg(QFileInfo(path).completeBaseName()));
    });

    connect(m_catalog, &SoundCatalog::imageReady, this,
            [this](const QString &url, const QByteArray &data) {
        QWidget *slot = m_imageSlots.value(url);
        if (!slot) {
            return; // страницу успели сменить, класть некуда
        }
        QPixmap pixmap;
        if (pixmap.loadFromData(data)) {
            static_cast<Avatar *>(slot)->setImage(
                pixmap.scaled(68, 68, Qt::KeepAspectRatioByExpanding,
                              Qt::SmoothTransformation));
        }
    });

    connect(m_catalog, &SoundCatalog::previewReady, this, [this](const QString &path) {
        if (m_previewVoice != 0) {
            m_engine->stopVoice(m_previewVoice);
        }
        m_previewData = m_decoder->acquire(path.toStdString());
        m_previewVoice = m_engine->play(m_previewData, 0, previewGain(),
                                        AudioEngine::ToMonitorOnly);
        m_previewStarted = false;
        m_previewStartedAt = QDateTime::currentMSecsSinceEpoch();
        m_previewTick->start();
        updatePlayButtons();
    });

    // Часы полосы. Заведены только на время звучания: их останавливает
    // и конец звука, и нажатие «стоп», и закрытие окна.
    m_previewTick = new QTimer(this);
    m_previewTick->setInterval(60);
    connect(m_previewTick, &QTimer::timeout, this, &CatalogWindow::onPreviewTick);

    // Показываем что-нибудь сразу: пустое окно выглядит как сломанное.
    setStatus(tr("Ищу…"));
    m_catalog->search(QString());
}

void CatalogWindow::closeEvent(QCloseEvent *event)
{
    stopPreview();
    QWidget::closeEvent(event);
}

float CatalogWindow::previewGain() const
{
    return m_volume->value() / 100.0f;
}

void CatalogWindow::runSearch()
{
    setStatus(tr("Ищу…"));
    m_catalog->search(m_search->text());
}

void CatalogWindow::setStatus(const QString &text)
{
    m_status->setText(text);
}

void CatalogWindow::clearRows()
{
    stopPreview(false); // статус сейчас скажет тот, кто менял страницу
    m_playButtons.clear();
    m_imageSlots.clear();
    m_barSlots.clear();
    m_tagSlots.clear();

    // Растяжку в конце оставляем: без неё строки размажет по всей высоте.
    while (m_listLayout->count() > 1) {
        QLayoutItem *item = m_listLayout->takeAt(0);
        delete item->widget();
        delete item;
    }
}

void CatalogWindow::showResults(const QList<SoundCatalog::Entry> &entries,
                                int page, int pageCount)
{
    Q_UNUSED(page);
    Q_UNUSED(pageCount);

    clearRows();
    for (const SoundCatalog::Entry &entry : entries) {
        addRow(entry);
    }

    // Наверх при смене страницы: иначе новая открывается с середины, и
    // непонятно, сменилась ли она вообще.
    m_scroll->verticalScrollBar()->setValue(0);

    updatePager();

    if (entries.isEmpty()) {
        setStatus(tr("Ничего не нашлось — попробуй другое слово"));
    } else {
        setStatus(defaultStatus());
    }
}

QWidget *CatalogWindow::buildPager()
{
    auto *bar = new QWidget(this);
    auto *layout = new QHBoxLayout(bar);
    layout->setContentsMargins(0, 0, 0, 0);

    m_prev = new QToolButton(bar);
    m_prev->setText(QStringLiteral("‹"));
    m_prev->setToolTip(tr("Предыдущая страница"));
    m_prev->setCursor(Qt::PointingHandCursor);
    connect(m_prev, &QToolButton::clicked, this, [this] {
        m_catalog->openPage(m_catalog->currentPage() - 1);
        setStatus(tr("Листаю…"));
    });

    m_next = new QToolButton(bar);
    m_next->setText(QStringLiteral("›"));
    m_next->setToolTip(tr("Следующая страница"));
    m_next->setCursor(Qt::PointingHandCursor);
    connect(m_next, &QToolButton::clicked, this, [this] {
        m_catalog->openPage(m_catalog->currentPage() + 1);
        setStatus(tr("Листаю…"));
    });

    // Поле, а не подпись: на 36 страницах доходить до нужной стрелками
    // — тридцать пять нажатий, и каждое лезет в сеть.
    m_pageBox = new QSpinBox(bar);
    m_pageBox->setMinimum(1);
    m_pageBox->setMaximum(1);
    m_pageBox->setAlignment(Qt::AlignCenter);
    m_pageBox->setKeyboardTracking(false); // прыгать на каждую набранную цифру нельзя
    m_pageBox->setToolTip(tr("Введи номер страницы и нажми Enter"));
    connect(m_pageBox, &QSpinBox::valueChanged, this, [this](int page) {
        if (page != m_catalog->currentPage()) {
            setStatus(tr("Листаю…"));
            m_catalog->openPage(page);
        }
    });

    m_pageTotal = new QLabel(bar);

    layout->addStretch(1);
    layout->addWidget(m_prev);
    layout->addWidget(new QLabel(tr("Страница"), bar));
    layout->addWidget(m_pageBox);
    layout->addWidget(m_pageTotal);
    layout->addWidget(m_next);
    layout->addStretch(1);
    return bar;
}

void CatalogWindow::updatePager()
{
    const int page = m_catalog->currentPage();
    const int count = m_catalog->pageCount();

    // Блокируем сигнал: иначе установка значения сама попросит переход
    // на ту же страницу, которую мы только что открыли.
    {
        QSignalBlocker blocker(m_pageBox);
        m_pageBox->setMaximum(qMax(1, count));
        m_pageBox->setValue(page);
    }
    m_pageTotal->setText(tr("из %1").arg(count));
    m_prev->setEnabled(page > 1);
    m_next->setEnabled(page < count);
}

void CatalogWindow::addRow(const SoundCatalog::Entry &entry)
{
    auto *row = new CatalogRow(m_list);
    row->onClick = [this, entry] { togglePreview(entry); };

    // Ссылка на источник: посмотреть, откуда звук и кто его выложил.
    row->onRightClick = [entry] {
        const QString url = SoundCatalog::pageUrlFor(entry);
        if (!url.isEmpty()) {
            QDesktopServices::openUrl(QUrl(url));
        }
    };

    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(8, 5, 6, 5);
    layout->setSpacing(10);

    // --- значок ---
    QColor color;
    if (!entry.color.isEmpty()) {
        color = QColor(QStringLiteral("#") + entry.color);
    }
    auto *avatar = new Avatar(entry.name, color, row);
    if (!entry.imageUrl.isEmpty()) {
        m_imageSlots.insert(entry.imageUrl, avatar);
        m_catalog->fetchImage(entry.imageUrl);
    }
    layout->addWidget(avatar);

    // --- две строки одинаковой высоты ---
    //
    // Вторая строка есть всегда, даже когда показывать в ней нечего.
    // Так все строки списка одного роста, и появление полосы во время
    // звучания не двигает соседей под курсором.
    auto *text = new QWidget(row);
    auto *textLayout = new QVBoxLayout(text);
    textLayout->setContentsMargins(0, 0, 0, 0);
    textLayout->setSpacing(1);

    auto *name = new ElidedLabel(entry.name, text);
    name->setTextFormat(Qt::PlainText);
    // Полный текст никуда не девается — он во всплывающей подсказке.
    name->setToolTip(entry.description.isEmpty() ? entry.name : entry.description);
    textLayout->addWidget(name);

    auto *second = new QWidget(text);
    second->setFixedHeight(14);
    auto *secondLayout = new QHBoxLayout(second);
    secondLayout->setContentsMargins(0, 0, 0, 0);

    auto *tags = new ElidedLabel(entry.tags, second);
    QFont small = tags->font();
    small.setPointSizeF(small.pointSizeF() * 0.85);
    tags->setFont(small);
    tags->setEnabled(false);
    tags->setToolTip(entry.tags);
    secondLayout->addWidget(tags);

    auto *bar = new PreviewBar(second);
    bar->hide();
    bar->onSeek = [this, entry](double part) {
        if (m_playingUrl != entry.soundUrl || m_previewVoice == 0 || !m_previewData) {
            return;
        }
        const qint64 frames = qint64(m_previewData->durationMs() * part) * kSampleRate / 1000;
        m_engine->seek(m_previewVoice, frames);
    };
    secondLayout->addWidget(bar);

    m_barSlots.insert(entry.soundUrl, bar);
    m_tagSlots.insert(entry.soundUrl, tags);

    textLayout->addWidget(second);
    layout->addWidget(text, 1);

    // --- кнопки ---
    auto *play = new QToolButton(row);
    play->setText(QStringLiteral("▶"));
    play->setToolTip(tr("Послушать — только в наушники"));
    play->setCursor(Qt::PointingHandCursor);
    play->setFixedWidth(28);
    connect(play, &QToolButton::clicked, this, [this, entry] { togglePreview(entry); });
    m_playButtons.insert(entry.soundUrl, play);

    auto *add = new QToolButton(row);
    add->setText(QStringLiteral("+"));
    add->setToolTip(tr("Добавить в категорию…"));
    add->setPopupMode(QToolButton::InstantPopup);
    add->setCursor(Qt::PointingHandCursor);
    add->setFixedWidth(28);
    // Стрелку меню убираем: рядом с плюсом она читается как второй значок,
    // и кнопка перестаёт выглядеть кнопкой.
    add->setStyleSheet(QStringLiteral("QToolButton::menu-indicator { image: none; }"));

    auto *menu = new QMenu(add);
    const QString rootLabel = SoundLibrary::rootCategoryLabel();

    auto addTarget = [this, entry, menu](const QString &label, const QString &subdir) {
        QAction *action = menu->addAction(label);
        connect(action, &QAction::triggered, this, [this, entry, subdir] {
            const QString dir = subdir.isEmpty()
                ? m_library->rootPath()
                : m_library->rootPath() + QLatin1Char('/') + subdir;
            setStatus(tr("Скачиваю «%1»…").arg(entry.name));
            m_catalog->download(entry, dir);
        });
    };

    addTarget(rootLabel, QString());
    const QStringList categories = m_library->categories();
    if (!categories.isEmpty()) {
        menu->addSeparator();
        for (const QString &category : categories) {
            if (category != rootLabel) {
                addTarget(category, category);
            }
        }
    }
    add->setMenu(menu);

    layout->addWidget(play);
    layout->addWidget(add);

    m_listLayout->insertWidget(m_listLayout->count() - 1, row);
}

void CatalogWindow::togglePreview(const SoundCatalog::Entry &entry)
{
    if (m_playingUrl == entry.soundUrl) {
        stopPreview();
        return;
    }

    stopPreview();
    m_playingUrl = entry.soundUrl;
    if (QWidget *bar = m_barSlots.value(m_playingUrl)) {
        bar->show();
    }
    if (QWidget *tags = m_tagSlots.value(m_playingUrl)) {
        tags->hide();
    }
    updatePlayButtons();

    setStatus(tr("Слушаю «%1»…").arg(entry.name));
    m_catalog->fetchForPreview(entry);
}

QString CatalogWindow::defaultStatus() const
{
    if (m_catalog->isCapped()) {
        return m_search->text().trimmed().isEmpty()
            ? tr("Каталог отдаёт не всё сразу. Ищи по названию — найдётся "
                 "и то, чего нет в этом списке.")
            : tr("Слишком много совпадений, каталог показал не все. "
                 "Уточни запрос.");
    }
    return tr("Найдено: %1").arg(m_catalog->totalFound());
}

void CatalogWindow::stopPreview(bool restoreStatus)
{
    m_previewTick->stop();

    if (m_previewVoice != 0) {
        m_engine->stopVoice(m_previewVoice);
        m_previewVoice = 0;
    }
    m_previewData.reset();
    m_previewStarted = false;

    if (QWidget *bar = m_barSlots.value(m_playingUrl)) {
        bar->hide();
    }
    if (QWidget *tags = m_tagSlots.value(m_playingUrl)) {
        tags->show();
    }
    m_playingUrl.clear();
    updatePlayButtons();

    // «Слушаю такой-то» после окончания звука — вранье на экране.
    if (restoreStatus) {
        setStatus(defaultStatus());
    }
}

void CatalogWindow::onPreviewTick()
{
    if (m_previewVoice == 0) {
        m_previewTick->stop();
        return;
    }

    const qint64 position = m_engine->position(m_previewVoice);

    if (position >= 0) {
        m_previewStarted = true;
    } else if (!m_previewStarted) {
        // Между play() и первым квантом движка положения ещё нет. Без этой
        // отсрочки полоса решала бы, что звук кончился, в тот же миг, когда
        // он начался, — и квадратик мигал бы, не успев появиться.
        if (QDateTime::currentMSecsSinceEpoch() - m_previewStartedAt < 1000) {
            return;
        }
        stopPreview();
        return;
    } else {
        // Вот он, конец: движок больше не знает такого голоса. Раньше это
        // некому было заметить, и квадратик висел до следующего нажатия.
        stopPreview();
        return;
    }

    // static_cast, а не qobject_cast: у полосы нет Q_OBJECT, и это
    // намеренно. Приведение безопасно — в этот список кладутся только
    // PreviewBar, больше туда попасть нечему.
    auto *bar = static_cast<PreviewBar *>(m_barSlots.value(m_playingUrl));
    if (bar && m_previewData) {
        bar->setProgress(position * 1000 / 48000, m_previewData->durationMs());
    }
}

void CatalogWindow::updatePlayButtons()
{
    for (auto it = m_playButtons.constBegin(); it != m_playButtons.constEnd(); ++it) {
        const bool playing = (it.key() == m_playingUrl);
        it.value()->setText(playing ? QStringLiteral("■") : QStringLiteral("▶"));
        it.value()->setToolTip(playing ? tr("Остановить")
                                       : tr("Послушать — только в наушники"));
    }
}

} // namespace sp
