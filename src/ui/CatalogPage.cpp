#include "ui/CatalogPage.h"

#include "core/Settings.h"
#include "ui/Controls.h"
#include "ui/SearchField.h"
#include "ui/Theme.h"

#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QUrl>
#include <QVBoxLayout>

namespace sp {
namespace {

constexpr int kRowHeight = 54;

} // namespace

/// One hit. The whole row listens; the plus adds.
class CatalogRow : public QWidget {
public:
    explicit CatalogRow(QWidget *parent) : QWidget(parent)
    {
        setAttribute(Qt::WA_Hover);
        setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
    }

    void setEntry(const SoundCatalog::Entry &entry)
    {
        m_name = entry.name;
        m_page = SoundCatalog::pageUrlFor(entry);
        // Their colours come both nearly black and acid bright. The hue is
        // kept, the rest is brought to where a letter can be read on it.
        const QColor theirs(QStringLiteral("#") + entry.color);
        m_tint = !entry.color.isEmpty() && theirs.isValid() && theirs.hslSaturation() > 30
            ? QColor::fromHsl(std::max(0, theirs.hslHue()), std::min(theirs.hslSaturation(), 150),
                              Theme::now().dark ? 170 : 165)
            : Theme::hue(int(qHash(entry.name) % 6));
        setAccessibleName(entry.name);
        live.jump(0);
        update();
    }
    /// Named: there is a sound of this name already, though it may well be a
    /// different one, half the catalog is called "Vine boom". Added: this very
    /// one has just been taken.
    enum class State { New, Coming, Named, Added };
    void setState(State state)
    {
        if (m_state != state) {
            m_state = state;
            update();
        }
    }

    std::function<void()> onPress;
    std::function<void()> onAdd;
    Motion live{this, 140};

protected:
    void enterEvent(QEnterEvent *) override { m_hover.to(1); }
    void leaveEvent(QEvent *) override { m_hover.to(0); m_onPlus = false; }
    void mouseMoveEvent(QMouseEvent *event) override
    {
        const bool plus = event->position().x() > width() - 48;
        if (plus != m_onPlus) {
            m_onPlus = plus;
            setToolTip(plus && m_state == State::Named
                ? QCoreApplication::translate("sp::CatalogPage",
                      "You have a sound of this name. Press to add this one too") : QString());
            update();
        }
    }
    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() != Qt::LeftButton) {
            return;
        }
        if (event->position().x() > width() - 48) {
            if (m_state == State::New || m_state == State::Named) {
                onAdd();
            }
        } else {
            onPress();
        }
    }
    void contextMenuEvent(QContextMenuEvent *) override
    {
        // To the sound's page: to see where it came from and who put it up.
        if (!m_page.isEmpty()) {
            QDesktopServices::openUrl(m_page);
        }
    }
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        const Look &l = Theme::now();
        const QColor idle = Theme::mix(l.tile, l.hover, m_hover.value());
        Draw::round(painter, rect(), 7, Theme::mix(idle, l.own, live.value()));
        const QColor ink = Theme::mix(l.text, l.ownInk, live.value());

        const QRectF badge(9, (height() - 36) / 2, 36, 36);
        Draw::round(painter, badge, 5, m_tint);
        const QColor mark(0x18, 0x14, 0x08);
        if (live.value() > 0.5) {
            Icons::paint(painter, Icon::Stop, badge.adjusted(8, 8, -8, -8), mark);
        } else {
            painter.setFont(Theme::title(20, 700));
            painter.setPen(mark);
            painter.drawText(badge, Qt::AlignCenter, m_name.left(1).toUpper());
        }

        const QFont font = Theme::title(18);
        painter.setFont(font);
        painter.setPen(ink);
        const QRect name(57, 0, width() - 57 - 52, height());
        painter.drawText(name, int(Qt::AlignLeft | Qt::AlignVCenter) | Qt::TextSingleLine,
                         QFontMetrics(font).elidedText(m_name, Qt::ElideRight, name.width()));

        const QRectF plus(width() - 48, (height() - 42) / 2, 42, 42);
        const bool can = m_state == State::New || m_state == State::Named;
        if (m_onPlus && can) {
            Draw::round(painter, plus, 6, Theme::faded(ink, 0.12));
        }
        // Over a sound whose name is taken the tick gives way to a plus once
        // the mouse is on it: that is what the press will do.
        const bool tick = m_state == State::Added || (m_state == State::Named && !m_onPlus);
        painter.setOpacity(m_state == State::Coming ? 0.35 : 1);
        Icons::paint(painter, tick ? Icon::Check : Icon::Plus, plus.adjusted(10, 10, -10, -10),
                     tick ? Theme::mix(l.mute, l.ownInk, live.value()) : ink);
    }

private:
    QString m_name;
    QUrl    m_page;
    QColor  m_tint;
    State   m_state = State::New;
    bool    m_onPlus = false;
    Motion  m_hover{this};
};

// ---------------------------------------------------------------------------

CatalogPage::CatalogPage(Settings *settings, QWidget *parent)
    : QWidget(parent)
    , m_settings(settings)
    , m_catalog(new SoundCatalog(this))
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 14, 0, 0);
    root->setSpacing(0);

    auto *top = new QHBoxLayout;
    top->setContentsMargins(16, 0, 16, 0);
    top->setSpacing(10);
    m_search = new SearchField(tr("Search Myinstants"), this);
    connect(m_search, &QLineEdit::returnPressed, this, [this] { search(m_search->text()); });
    top->addWidget(m_search, 1);
    auto *into = new Label(tr("Add to"), this);
    into->setColor([] { return Theme::now().mute; });
    into->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    top->addWidget(into);
    m_target = new Choice(tr("The category new sounds go into"), this);
    m_target->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    connect(m_target, &QComboBox::currentIndexChanged, this, &CatalogPage::targetChanged);
    top->addWidget(m_target);
    root->addLayout(top);

    // --- how loud to listen ------------------------------------------------
    //
    // One volume for the whole catalog rather than one per sound: here they
    // are listened to in passing. Meme recordings are pushed to the limit in
    // mastering, so the usual value sits below unity.
    auto *second = new QHBoxLayout;
    second->setContentsMargins(17, 10, 16, 10);
    second->setSpacing(10);
    m_status = new Label({}, this);
    m_status->setFont(Theme::text(15));
    m_status->setColor([] { return Theme::now().mute; });
    m_status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    second->addWidget(m_status, 1);
    auto *caption = new Label(tr("Listening volume"), this);
    caption->setFont(Theme::text(15));
    caption->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    second->addWidget(caption);
    m_volume = new Slider(0, 150, 70, tr("Listening volume"), this);
    m_volume->setFixedWidth(150);
    m_volume->setValue(m_settings->catalogVolume());
    second->addWidget(m_volume);
    m_volumeText = new Label({}, this);
    m_volumeText->setFont(Theme::text(15));
    m_volumeText->setColor([] { return Theme::now().mute; });
    m_volumeText->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_volumeText->setFixedWidth(48);
    second->addWidget(m_volumeText);
    root->addLayout(second);
    const auto showVolume = [this](int value) {
        m_volumeText->setText(QStringLiteral("%1 %").arg(value));
    };
    showVolume(m_volume->value());
    connect(m_volume, &QAbstractSlider::valueChanged, this, [this, showVolume](int value) {
        m_settings->setCatalogVolume(value);
        showVolume(value);
        Q_EMIT gainChanged(gain());
    });

    // --- the hits ----------------------------------------------------------
    m_scroll = new QScrollArea(this);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list = new QWidget(m_scroll);
    m_scroll->setWidget(m_list);
    root->addWidget(m_scroll, 1);

    // --- when there is no list ---------------------------------------------
    //
    // In the middle and in full, with something to do about it. A line in the
    // corner that ends in an ellipsis just looks like a broken program.
    m_trouble = new QWidget(this);
    auto *trouble = new QVBoxLayout(m_trouble);
    trouble->setContentsMargins(40, 0, 40, 30);
    trouble->setSpacing(18);
    trouble->addStretch(1);
    m_troubleText = new QLabel(m_trouble);
    m_troubleText->setFont(Theme::text(16));
    m_troubleText->setWordWrap(true);
    m_troubleText->setAlignment(Qt::AlignCenter);
    trouble->addWidget(m_troubleText);
    auto *ways = new QHBoxLayout;
    ways->setSpacing(10);
    ways->addStretch(1);
    auto *site = new Button(tr("Open the site"), m_trouble, Button::Kind::Solid);
    connect(site, &QAbstractButton::clicked, this, [this] {
        // With what was being looked for: it has been typed once already.
        QDesktopServices::openUrl(SoundCatalog::searchUrl(m_search->text().trimmed()));
    });
    ways->addWidget(site);
    auto *again = new Button(tr("Try again"), m_trouble);
    connect(again, &QAbstractButton::clicked, this, [this] { search(m_search->text()); });
    ways->addWidget(again);
    ways->addStretch(1);
    trouble->addLayout(ways);
    trouble->addStretch(2);
    m_trouble->hide();
    root->addWidget(m_trouble, 1);

    m_pager = new QWidget(this);
    auto *pager = new QHBoxLayout(m_pager);
    pager->setContentsMargins(16, 6, 16, 8);
    pager->setSpacing(6);
    pager->addStretch(1);
    m_prev = new Button(Icon::Left, tr("Previous page"), m_pager);
    m_prev->setHeight(36);
    connect(m_prev, &QAbstractButton::clicked, this, [this] {
        setStatus(tr("Turning the page…"));
        m_catalog->openPage(m_catalog->currentPage() - 1);
    });
    pager->addWidget(m_prev);
    // A field rather than a label: across thirty-six pages, reaching the one
    // you want with the arrows is thirty-five presses, and every one of them
    // goes to the network.
    m_page = new QSpinBox(m_pager);
    m_page->setMinimum(1);
    m_page->setAlignment(Qt::AlignCenter);
    m_page->setKeyboardTracking(false);
    m_page->setFixedWidth(52);
    m_page->setAccessibleName(tr("Page"));
    m_page->setToolTip(tr("Type a page number and press Enter"));
    connect(m_page, &QSpinBox::valueChanged, this, [this](int page) {
        if (page != m_catalog->currentPage()) {
            setStatus(tr("Turning the page…"));
            m_catalog->openPage(page);
        }
    });
    pager->addWidget(m_page);
    m_pages = new Label({}, m_pager);
    m_pages->setColor([] { return Theme::now().mute; });
    m_pages->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    pager->addWidget(m_pages);
    m_next = new Button(Icon::Right, tr("Next page"), m_pager);
    m_next->setHeight(36);
    connect(m_next, &QAbstractButton::clicked, this, [this] {
        setStatus(tr("Turning the page…"));
        m_catalog->openPage(m_catalog->currentPage() + 1);
    });
    pager->addWidget(m_next);
    pager->addStretch(1);
    m_pager->hide();
    root->addWidget(m_pager);

    // --- the network -------------------------------------------------------
    connect(m_catalog, &SoundCatalog::results, this, &CatalogPage::showResults);
    connect(m_catalog, &SoundCatalog::noMorePages, this, [this] {
        updatePager();
        setStatus(tr("That was the last page"));
    });
    connect(m_catalog, &SoundCatalog::failed, this, [this](const QString &reason) {
        showTrouble(tr("The catalog did not answer: %1").arg(reason));
    });
    connect(m_catalog, &SoundCatalog::refused, this, [this] {
        showTrouble(tr("Myinstants does not let programs in right now.\n\n"
                       "In a browser it is open: download a sound there and drop the file on "
                       "this window."));
    });
    connect(m_catalog, &SoundCatalog::changed, this, [this] {
        showTrouble(tr("The site answers, but its pages have changed and Pipecast cannot read "
                       "them any more.\n\n"
                       "In a browser it is open: download a sound there and drop the file on "
                       "this window."));
    });
    connect(m_catalog, &SoundCatalog::previewReady, this,
            [this](const QString &url, const QString &file) {
        // Stopped while it was on its way, or another row has been pressed
        // since: answers come back in any order, and a slow one must not
        // start over the sound that was asked for after it.
        if (url == m_currentUrl) {
            m_playingFile = file;
            Q_EMIT previewReady(file, m_current.name);
        }
    });
    connect(m_catalog, &SoundCatalog::previewFailed, this,
            [this](const QString &url, const QString &reason) {
        if (url == m_currentUrl) {
            m_currentUrl.clear();
            updateRows();
            setStatus(restingStatus());
            Q_EMIT failed(tr("It could not be downloaded: %1").arg(reason));
        }
    });
    connect(m_catalog, &SoundCatalog::downloaded, this, [this](const QString &url, const QString &path) {
        const QString category = m_coming.take(url);
        m_added.insert(url, path);
        setStatus(restingStatus());
        Q_EMIT added(path, category);
        updateRows();
        Q_EMIT addingChanged();
    });
    connect(m_catalog, &SoundCatalog::downloadFailed, this,
            [this](const QString &url, const QString &reason) {
        m_coming.remove(url);
        updateRows();
        Q_EMIT addingChanged();
        setStatus(restingStatus());
        Q_EMIT failed(tr("It could not be downloaded: %1").arg(reason));
    });
}

void CatalogPage::open()
{
    if (!m_opened) {
        search(QString());
    }
}

void CatalogPage::search(const QString &query)
{
    m_opened = true;
    m_searched = query.trimmed();
    if (m_search->text() != query) {
        m_search->setText(query);
    }
    setStatus(tr("Searching…"));
    m_catalog->search(query);
}

float CatalogPage::gain() const { return float(m_volume->value()) / 100.0f; }

void CatalogPage::setTargets(const QStringList &categories, const QString &current)
{
    const QSignalBlocker blocker(m_target);
    const QString kept = m_target->count() ? m_target->currentText() : current;
    m_target->clear();
    m_target->addItems(categories);
    m_target->setCurrentIndex(std::max(0, m_target->findText(kept)));
    m_target->updateGeometry();
    Q_EMIT targetChanged();
}

QString CatalogPage::target() const { return m_target->currentText(); }

void CatalogPage::setStatus(const QString &text) { m_status->setText(text); }

void CatalogPage::showTrouble(const QString &text)
{
    const bool trouble = !text.isNull();
    m_troubleText->setText(text);
    m_trouble->setVisible(trouble);
    m_scroll->setVisible(!trouble);
    if (trouble) {
        m_pager->hide();
        setStatus({});
    }
}

QString CatalogPage::restingStatus() const
{
    if (m_entries.isEmpty()) {
        return tr("Nothing found — try another word");
    }
    // The site does not say how many there are. Until its last page has been
    // seen only the least possible number is known, and that is what is said.
    const int before = (m_catalog->currentPage() - 1) * SoundCatalog::kPageSize;
    const int seen = before + int(m_entries.size());
    if (m_searched.isEmpty()) {
        return tr("Popular now");
    }
    return m_catalog->hasNext() ? tr("Found: at least %1").arg(seen) : tr("Found: %1").arg(seen);
}

void CatalogPage::showResults(const QList<SoundCatalog::Entry> &entries)
{
    showTrouble({});
    m_entries = entries;
    while (m_rows.size() < entries.size()) {
        auto *row = new CatalogRow(m_list);
        const int index = int(m_rows.size());
        row->onPress = [this, index] { press(index); };
        row->onAdd = [this, index] {
            if (index < m_entries.size()) {
                add(m_entries.at(index));
            }
        };
        m_rows.append(row);
    }
    for (int i = 0; i < m_rows.size(); ++i) {
        const bool used = i < entries.size();
        m_rows.at(i)->setVisible(used);
        if (used) {
            m_rows.at(i)->setEntry(entries.at(i));
        }
    }
    layoutRows();
    updateRows();
    // Back to the top: otherwise the new page opens halfway down, and there is
    // no telling whether it changed at all.
    m_scroll->verticalScrollBar()->setValue(0);
    updatePager();
    setStatus(restingStatus());
}

void CatalogPage::resizeEvent(QResizeEvent *) { layoutRows(); }

void CatalogPage::layoutRows()
{
    const int width = m_scroll->viewport()->width();
    const int columns = std::max(1, (width - 32 + 10) / 310);
    const int each = (width - 32 - 10 * (columns - 1)) / columns;
    const int count = int(std::min(m_entries.size(), m_rows.size()));
    for (int i = 0; i < count; ++i) {
        m_rows.at(i)->setGeometry(16 + (i % columns) * (each + 10),
                                  2 + (i / columns) * (kRowHeight + 8), each, kRowHeight);
    }
    const int rows = (count + columns - 1) / columns;
    m_list->resize(width, 2 + rows * (kRowHeight + 8) + 4);
    // The list has just become long enough for a scroll bar, or stopped being
    // so, and there is another width to share out.
    if (m_scroll->viewport()->width() != width) {
        const int now = m_scroll->viewport()->width();
        if (now != m_laidOutFor) {
            m_laidOutFor = now;
            layoutRows();
        }
    }
}

void CatalogPage::updateRows()
{
    for (int i = 0; i < m_entries.size() && i < m_rows.size(); ++i) {
        const SoundCatalog::Entry &entry = m_entries.at(i);
        const bool current = !m_currentUrl.isEmpty() && entry.soundUrl == m_currentUrl;
        m_rows.at(i)->live.to(current ? 1 : 0);
        const QString file = SoundCatalog::fileNameFor(entry.name, entry.soundUrl);
        m_rows.at(i)->setState(
            m_coming.contains(entry.soundUrl)  ? CatalogRow::State::Coming
            : isAdded(entry.soundUrl) ? CatalogRow::State::Added
            : isKnown && isKnown(QFileInfo(file).completeBaseName()) ? CatalogRow::State::Named
                                                                     : CatalogRow::State::New);
    }
}

bool CatalogPage::isAdded(const QString &soundUrl) const
{
    const QString path = m_added.value(soundUrl);
    return !path.isEmpty() && QFileInfo::exists(path);
}

void CatalogPage::updatePager()
{
    const int page = m_catalog->currentPage();
    const int last = m_catalog->lastPage();
    {
        // Setting the value would otherwise itself ask to go to the very page
        // that has just been opened.
        const QSignalBlocker blocker(m_page);
        m_page->setMaximum(last > 0 ? last : SoundCatalog::kLastPage);
        m_page->setValue(page);
    }
    m_pages->setText(last > 0 ? tr("of %1").arg(last) : QString());
    m_prev->setEnabled(page > 1);
    m_next->setEnabled(m_catalog->hasNext());
    m_pager->setVisible(page > 1 || m_catalog->hasNext());
}

void CatalogPage::press(int index)
{
    if (index < 0 || index >= m_entries.size()) {
        return;
    }
    const SoundCatalog::Entry entry = m_entries.at(index);
    if (entry.soundUrl == m_currentUrl) {
        m_currentUrl.clear();
        updateRows();
        setStatus(restingStatus());
        Q_EMIT stopRequested();
        return;
    }
    Q_EMIT stopRequested();
    m_currentUrl = entry.soundUrl;
    m_current = entry;
    m_playingFile.clear();
    updateRows();
    setStatus(tr("Fetching \"%1\"…").arg(entry.name));
    m_catalog->fetchForPreview(entry);
}

void CatalogPage::setPlaying(const QString &file)
{
    if (!file.isEmpty()) {
        setStatus(restingStatus());
        return;
    }
    // It has ended, or was stopped from elsewhere. "Playing" after the sound
    // is over would be a lie on the screen. What is still being fetched has not
    // begun yet and stays.
    if (!m_playingFile.isEmpty()) {
        m_playingFile.clear();
        m_currentUrl.clear();
        updateRows();
        setStatus(restingStatus());
    }
}

/// Not looked up among the rows: the page may have been turned since.
void CatalogPage::addCurrent() { add(m_current); }

void CatalogPage::add(const SoundCatalog::Entry &entry)
{
    // A second press while the first is still on its way would add it twice.
    if (entry.soundUrl.isEmpty() || m_coming.contains(entry.soundUrl)
        || isAdded(entry.soundUrl) || !folderFor) {
        return;
    }
    m_coming.insert(entry.soundUrl, target());
    updateRows();
    Q_EMIT addingChanged();
    setStatus(tr("Downloading \"%1\"…").arg(entry.name));
    m_catalog->download(entry, folderFor(target()));
}

} // namespace sp
