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

/// A row of the list. The whole thing is clickable, not just the button:
/// hitting a small triangle with the mouse ten times in a row is needless
/// work.
///
/// Deliberately without Q_OBJECT: no signals are needed here, an ordinary
/// callback is enough, and without the macro there is no need for moc
/// either.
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

/// A label that knows how to shrink.
///
/// An ordinary QLabel demands as much room as its text needs and pushes
/// the row apart. Catalog hits sometimes have tags a whole line long
/// ("outro song meme tiktok tik tok memes music discord xbox playstations
/// games"), and that sent the buttons on the right off the edge of the
/// window.
///
/// Here the text is elided to the actual width, and the label itself
/// agrees to be any size: the row dictates the size rather than the
/// text.
///
/// The status line at the bottom of the window has the same trouble, and
/// it is worse there: it demands its width from the window itself. The
/// longest hint runs to 640 px, and the window is 640 px wide instead of
/// 560 — the whole catalog is stretched by one sentence. In Russian the
/// same sentence took 515 px and fitted, so nothing showed until the
/// translation.
class ElidedLabel : public QLabel {
public:
    ElidedLabel(const QString &text, QWidget *parent)
        : QLabel(parent)
        , m_full(text)
    {
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        setMinimumWidth(0);
    }

    /// The full text, of which whatever fits is shown. The rest goes into
    /// the tooltip: a message cut short must still be readable somehow.
    void setFullText(const QString &text)
    {
        m_full = text;
        setToolTip(text);
        QLabel::setText(fontMetrics().elidedText(m_full, Qt::ElideRight, width()));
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

/// A hit's icon. Every row has one, and that is the point: the picture
/// used to belong to one entry in ten, and the list looked ragged — some
/// rows indented, some not.
///
/// Where there is no picture we draw a coloured square with the first
/// letter. The colour is the very one the sound is tinted with in the
/// catalog — we have the data already, and the list stops being a column
/// of identical text.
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

        // The fill is muted and the letter is at full strength: other
        // people's colours come both nearly black and acid bright, and
        // either has to be readable.
        QColor fill = m_color;
        fill.setAlphaF(0.22f);
        painter.fillPath(shape, fill);

        QFont bold = font();
        bold.setBold(true);
        bold.setPointSizeF(bold.pointSizeF() * 1.1);
        painter.setFont(bold);

        QColor letter = m_color;
        if (letter.lightness() < 90) {
            letter = letter.lighter(220); // nearly black is invisible on dark
        }
        painter.setPen(letter);
        painter.drawText(rect(), Qt::AlignCenter, m_letter);
    }

private:
    QString m_letter;
    QColor  m_color;
    QPixmap m_image;
};

/// The progress bar under the name: it shows how long the sound runs,
/// where it is now, and you can poke anywhere on it to seek.
///
/// Ours rather than a QSlider: a slider under the mouse looks like
/// something to be dragged, whereas here one press is what is wanted. Plus
/// the time is written on the bar, and there is no way to put it inside a
/// slider.
class PreviewBar : public QWidget {
public:
    explicit PreviewBar(QWidget *parent) : QWidget(parent)
    {
        setFixedHeight(14);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    /// A fraction from zero to one — how far the sound has got.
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

        // The time is MEASURED first and given room, and only then is the
        // track drawn in what is left. The track used to run the full
        // width with the time written over it — the digits merged into the
        // bar and could not be read.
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

    /// The track's width without the room for the time — seeking is
    /// computed from it.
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
        // Computed from the width of the TRACK rather than of the whole
        // widget: otherwise a press near the right edge would land
        // somewhere other than where the bar points.
        if (onSeek) {
            onSeek(qBound(0.0, double(event->position().x()) / trackWidth(), 1.0));
        }
        event->accept();
    }

    /// The press must not reach the row: otherwise seeking would also
    /// stop the very sound it is being done for.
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
    setWindowTitle(tr("Sound catalog — Pipecast"));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("pipecast")));
    resize(560, 640);

    auto *root = new QVBoxLayout(this);
    root->setSpacing(8);

    // --- the search --------------------------------------------------------
    auto *searchRow = new QHBoxLayout;

    m_search = new QLineEdit(this);
    m_search->setPlaceholderText(tr("Find a sound…"));
    m_search->setClearButtonEnabled(true);
    connect(m_search, &QLineEdit::returnPressed, this, &CatalogWindow::runSearch);

    auto *go = new QPushButton(tr("Search"), this);
    connect(go, &QPushButton::clicked, this, &CatalogWindow::runSearch);

    searchRow->addWidget(m_search, 1);
    searchRow->addWidget(go);
    searchRow->addWidget(helpButton(
        tr("The sounds come from the open Myinstants catalog.\n\n"
           "Clicking a row previews the hit — in your headphones only. Nothing "
           "reaches the microphone until the sound has been added and pressed in "
           "the soundboard itself. Clicking again stops it.\n\n"
           "A right click on a row opens the sound's page in the catalog.\n\n"
           "The catalog hands back no more than 1800 entries at a time and does "
           "not say how many there really are. Searching by name reaches things "
           "the general list does not hold — and it understands other languages "
           "than English."), this));
    root->addLayout(searchRow);

    // --- the preview volume ------------------------------------------------
    //
    // One for the whole window rather than one per sound: here they are
    // listened to in passing, one after another, and there is no point
    // setting each one separately. Meme recordings are pushed to the limit
    // in mastering, so the default sits below unity.
    auto *volumeRow = new QHBoxLayout;
    volumeRow->addWidget(new QLabel(tr("Preview volume"), this));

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
        // Picked up on the fly: turn it while a sound is playing and you
        // hear it at once, with no need to restart the preview.
        if (m_previewVoice != 0) {
            m_engine->setVoiceGain(m_previewVoice, previewGain());
        }
    });

    volumeRow->addWidget(m_volume, 1);
    volumeRow->addWidget(m_volumeValue);
    root->addLayout(volumeRow);

    // Exactly one line, always. The text used to wrap here, and when the
    // caption changed to the short "Listening…" the line collapsed from
    // two to one — and the whole list jumped up under the cursor with
    // it.
    //
    // Eliding, so that the line takes its width from the window rather
    // than giving the window its own: the longest hint here is wider than
    // the whole catalog.
    auto *status = new ElidedLabel(QString(), this);
    status->setWordWrap(false);
    status->setEnabled(false);
    status->setTextFormat(Qt::PlainText);
    status->setFixedHeight(status->fontMetrics().height());
    m_status = status;
    root->addWidget(m_status);

    // --- the list of hits --------------------------------------------------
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

    // --- connections to the catalog ----------------------------------------
    connect(m_catalog, &SoundCatalog::results, this, &CatalogWindow::showResults);
    connect(m_catalog, &SoundCatalog::failed, this, [this](const QString &reason) {
        setStatus(tr("The catalog did not answer: %1").arg(reason));
    });
    connect(m_catalog, &SoundCatalog::downloadFailed, this, [this](const QString &reason) {
        setStatus(tr("It did not work: %1").arg(reason));
        m_playingUrl.clear();
        updatePlayButtons();
    });

    connect(m_catalog, &SoundCatalog::downloaded, this, [this](const QString &path) {
        // The library watches the folders itself, but there is no point
        // waiting for its walk — the tile has to appear right after the
        // press.
        m_library->rescan();
        setStatus(tr("Added: %1").arg(QFileInfo(path).completeBaseName()));
    });

    connect(m_catalog, &SoundCatalog::imageReady, this,
            [this](const QString &url, const QByteArray &data) {
        QWidget *slot = m_imageSlots.value(url);
        if (!slot) {
            return; // the page has changed, there is nowhere to put it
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

    // The bar's clock. Running only while a sound plays: it is stopped by
    // the end of the sound, by pressing stop, and by closing the window.
    m_previewTick = new QTimer(this);
    m_previewTick->setInterval(60);
    connect(m_previewTick, &QTimer::timeout, this, &CatalogWindow::onPreviewTick);

    // Show something at once: an empty window looks broken.
    setStatus(tr("Searching…"));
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
    setStatus(tr("Searching…"));
    m_catalog->search(m_search->text());
}

void CatalogWindow::setStatus(const QString &text)
{
    // static_cast rather than qobject_cast: ElidedLabel has no Q_OBJECT,
    // and that is deliberate. The cast is safe — m_status is created right
    // here in the constructor and is nothing else.
    static_cast<ElidedLabel *>(m_status)->setFullText(text);
}

void CatalogWindow::clearRows()
{
    stopPreview(false); // whoever changed the page will set the status
    m_playButtons.clear();
    m_imageSlots.clear();
    m_barSlots.clear();
    m_tagSlots.clear();

    // The stretch at the end stays: without it the rows would be smeared
    // across the whole height.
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

    // Back to the top when the page changes: otherwise the new one opens
    // halfway down, and there is no telling whether it changed at all.
    m_scroll->verticalScrollBar()->setValue(0);

    updatePager();

    if (entries.isEmpty()) {
        setStatus(tr("Nothing found — try another word"));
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
    m_prev->setToolTip(tr("Previous page"));
    m_prev->setCursor(Qt::PointingHandCursor);
    connect(m_prev, &QToolButton::clicked, this, [this] {
        m_catalog->openPage(m_catalog->currentPage() - 1);
        setStatus(tr("Turning the page…"));
    });

    m_next = new QToolButton(bar);
    m_next->setText(QStringLiteral("›"));
    m_next->setToolTip(tr("Next page"));
    m_next->setCursor(Qt::PointingHandCursor);
    connect(m_next, &QToolButton::clicked, this, [this] {
        m_catalog->openPage(m_catalog->currentPage() + 1);
        setStatus(tr("Turning the page…"));
    });

    // A field rather than a label: across 36 pages, reaching the one you
    // want with the arrows is thirty-five presses, and every one of them
    // goes to the network.
    m_pageBox = new QSpinBox(bar);
    m_pageBox->setMinimum(1);
    m_pageBox->setMaximum(1);
    m_pageBox->setAlignment(Qt::AlignCenter);
    m_pageBox->setKeyboardTracking(false); // must not jump on every digit typed
    m_pageBox->setToolTip(tr("Type a page number and press Enter"));
    connect(m_pageBox, &QSpinBox::valueChanged, this, [this](int page) {
        if (page != m_catalog->currentPage()) {
            setStatus(tr("Turning the page…"));
            m_catalog->openPage(page);
        }
    });

    m_pageTotal = new QLabel(bar);

    layout->addStretch(1);
    layout->addWidget(m_prev);
    layout->addWidget(new QLabel(tr("Page"), bar));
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

    // The signal is blocked: otherwise setting the value would itself ask
    // to go to the very page we have only just opened.
    {
        QSignalBlocker blocker(m_pageBox);
        m_pageBox->setMaximum(qMax(1, count));
        m_pageBox->setValue(page);
    }
    m_pageTotal->setText(tr("of %1").arg(count));
    m_prev->setEnabled(page > 1);
    m_next->setEnabled(page < count);
}

void CatalogWindow::addRow(const SoundCatalog::Entry &entry)
{
    auto *row = new CatalogRow(m_list);
    row->onClick = [this, entry] { togglePreview(entry); };

    // A link to the source: to see where the sound came from and who put
    // it up.
    row->onRightClick = [entry] {
        const QString url = SoundCatalog::pageUrlFor(entry);
        if (!url.isEmpty()) {
            QDesktopServices::openUrl(QUrl(url));
        }
    };

    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(8, 5, 6, 5);
    layout->setSpacing(10);

    // --- the icon ---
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

    // --- two lines of equal height ---
    //
    // The second line is always there, even when it has nothing to show.
    // That way every row of the list is the same height, and the progress
    // bar appearing during playback does not move the neighbours under the
    // cursor.
    auto *text = new QWidget(row);
    auto *textLayout = new QVBoxLayout(text);
    textLayout->setContentsMargins(0, 0, 0, 0);
    textLayout->setSpacing(1);

    auto *name = new ElidedLabel(entry.name, text);
    name->setTextFormat(Qt::PlainText);
    // The full text does not go anywhere — it is in the tooltip.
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

    // --- the buttons ---
    auto *play = new QToolButton(row);
    play->setText(QStringLiteral("▶"));
    play->setToolTip(tr("Preview — headphones only"));
    play->setCursor(Qt::PointingHandCursor);
    play->setFixedWidth(28);
    connect(play, &QToolButton::clicked, this, [this, entry] { togglePreview(entry); });
    m_playButtons.insert(entry.soundUrl, play);

    auto *add = new QToolButton(row);
    add->setText(QStringLiteral("+"));
    add->setToolTip(tr("Add to a category…"));
    add->setPopupMode(QToolButton::InstantPopup);
    add->setCursor(Qt::PointingHandCursor);
    add->setFixedWidth(28);
    // The menu arrow is removed: next to the plus it reads as a second
    // symbol, and the button stops looking like a button.
    add->setStyleSheet(QStringLiteral("QToolButton::menu-indicator { image: none; }"));

    auto *menu = new QMenu(add);
    const QString rootLabel = SoundLibrary::rootCategoryLabel();

    auto addTarget = [this, entry, menu](const QString &label, const QString &subdir) {
        QAction *action = menu->addAction(label);
        connect(action, &QAction::triggered, this, [this, entry, subdir] {
            const QString dir = subdir.isEmpty()
                ? m_library->rootPath()
                : m_library->rootPath() + QLatin1Char('/') + subdir;
            setStatus(tr("Downloading \"%1\"…").arg(entry.name));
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

    setStatus(tr("Listening to \"%1\"…").arg(entry.name));
    m_catalog->fetchForPreview(entry);
}

QString CatalogWindow::defaultStatus() const
{
    if (m_catalog->isCapped()) {
        return m_search->text().trimmed().isEmpty()
            ? tr("The catalog does not hand everything back at once. Search by "
                 "name and things absent from this list will turn up too.")
            : tr("Too many matches, and the catalog showed only some of them. "
                 "Narrow the query.");
    }
    return tr("Found: %1").arg(m_catalog->totalFound());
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

    // "Listening to such-and-such" after the sound has ended is a lie on
    // the screen.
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
        // Between play() and the engine's first quantum there is no
        // position yet. Without this grace period the bar would decide the
        // sound had ended at the very instant it began — and the stop
        // square would blink before it had even appeared.
        if (QDateTime::currentMSecsSinceEpoch() - m_previewStartedAt < 1000) {
            return;
        }
        stopPreview();
        return;
    } else {
        // Here is the end: the engine no longer knows such a voice. There
        // used to be nobody to notice this, and the square hung about
        // until the next press.
        stopPreview();
        return;
    }

    // static_cast rather than qobject_cast: the bar has no Q_OBJECT, and
    // that is deliberate. The cast is safe — only PreviewBars are put into
    // this list, and nothing else can get in.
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
        it.value()->setToolTip(playing ? tr("Stop")
                                       : tr("Preview — headphones only"));
    }
}

} // namespace sp
