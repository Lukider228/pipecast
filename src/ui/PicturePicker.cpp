#include "ui/PicturePicker.h"

#include "ui/Controls.h"
#include "ui/PageStack.h"
#include "ui/Pictures.h"
#include "ui/SearchField.h"
#include "ui/Theme.h"

#include <QBuffer>
#include <QImageReader>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollArea>
#include <QScrollBar>
#include <QThreadPool>

#include <algorithm>
#include <utility>

namespace sp {
namespace {

constexpr int kEdge = 18;
constexpr int kGap = 8;
constexpr int kLeastCell = 124;

} // namespace

/// One of the finds. It is pressed, and that is the picture.
class PicturePicker::Cell : public QAbstractButton {
public:
    Cell(const PictureSearch::Hit &hit, QWidget *parent) : QAbstractButton(parent), hit(hit)
    {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setAccessibleName(hit.words);
    }
    void setPicture(const QPixmap &picture)
    {
        m_picture = picture;
        m_shown.jump(0);
        m_shown.to(1);
    }
    const PictureSearch::Hit hit;
    bool asked = false;

protected:
    void enterEvent(QEnterEvent *event) override { m_hover.to(1); QAbstractButton::enterEvent(event); }
    void leaveEvent(QEvent *event) override { m_hover.to(0); QAbstractButton::leaveEvent(event); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);
        const Look &l = Theme::now();
        const QRectF box = rect();
        Draw::round(painter, box, 7, l.tile);
        if (!m_picture.isNull()) {
            QPainterPath shape;
            shape.addRoundedRect(box, 7, 7);
            painter.save();
            painter.setClipPath(shape);
            painter.setOpacity(m_shown.value());
            Pictures::paint(painter, box, m_picture);
            painter.restore();
        }
        if (const qreal ring = std::max(m_hover.value(), hasFocus() ? 1.0 : 0.0); ring > 0) {
            Draw::outline(painter, box, 7, Theme::faded(l.accent, ring), 3);
        }
    }

private:
    QPixmap m_picture;
    Motion  m_hover{this};
    Motion  m_shown{this, 180};
};

PicturePicker::PicturePicker(QWidget *over)
    : QWidget(over)
    , m_search(new PictureSearch(this))
    , m_pool(new QThreadPool(this))
{
    setFocusPolicy(Qt::StrongFocus);
    m_close = new Button(Icon::Close, tr("Close (Esc)"), this);
    m_close->setHeight(34);
    connect(m_close, &QAbstractButton::clicked, this, &PicturePicker::dismiss);
    m_own = new Button(tr("From its file"), this);
    m_own->setIcon(Icon::Note);
    m_disk = new Button(tr("From the computer…"), this);
    m_disk->setIcon(Icon::Folder);
    m_none = new Button(tr("No picture"), this);
    m_none->setIcon(Icon::Close);
    for (Button *button : {m_close, m_own, m_disk, m_none}) {
        button->setOnCard();
    }
    // Closed first and told after: whoever hears of it may open something else.
    connect(m_own, &QAbstractButton::clicked, this, [this] { dismiss(); Q_EMIT ownChosen(m_subject.sound); });
    connect(m_disk, &QAbstractButton::clicked, this, [this] { dismiss(); Q_EMIT diskRequested(m_subject.sound); });
    connect(m_none, &QAbstractButton::clicked, this, [this] { dismiss(); Q_EMIT cleared(m_subject.sound); });

    m_field = new SearchField(tr("Find on Tenor"), this);
    connect(m_field, &QLineEdit::returnPressed, this, [this] { search(m_field->text()); });
    m_scroll = new QScrollArea(this);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setFocusPolicy(Qt::NoFocus);
    m_wall = new QWidget;
    m_scroll->setWidget(m_wall);
    connect(m_scroll->verticalScrollBar(), &QScrollBar::valueChanged, this, &PicturePicker::fetchSeen);
    m_status = new Label({}, this);
    m_status->setAlignment(Qt::AlignCenter);
    m_status->setColor([] { return Theme::now().mute; });

    connect(m_search, &PictureSearch::found, this, &PicturePicker::showHits);
    connect(m_search, &PictureSearch::failed, this, [this](const QString &reason) { setStatus(tr("No answer: %1").arg(reason)); });
    connect(m_search, &PictureSearch::refused, this, [this] { setStatus(tr("Tenor does not let programs in just now")); });
    connect(m_search, &PictureSearch::changed, this, [this] {
        setStatus(tr("Tenor has changed its pages, and Pipecast cannot read them any more"));
    });
    connect(m_search, &PictureSearch::arrived, this, [this](const QString &url, const QByteArray &bytes) {
        m_bytes.insert(url, bytes);
        const auto cell = std::find_if(m_cells.begin(), m_cells.end(), [&url](Cell *one) { return one->hit.url == url; });
        if (cell == m_cells.end()) {
            return;
        }
        // Fifty of them come almost at once; read here, they would hold the window.
        m_pool->start([this, url, bytes, box = (*cell)->size() * devicePixelRatioF(), round = m_round] {
            QByteArray copy = bytes;
            QBuffer buffer(&copy);
            const QImage picture = QImageReader(&buffer).read().scaled(box, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            QMetaObject::invokeMethod(this, [this, url, picture, round] {
                for (Cell *cell : std::as_const(m_cells)) {
                    if (round == m_round && cell->hit.url == url && !picture.isNull()) {
                        cell->setPicture(QPixmap::fromImage(picture));
                    }
                }
            }, Qt::QueuedConnection);
        });
    });
    over->installEventFilter(this);
    hide();
}

PicturePicker::~PicturePicker()
{
    m_pool->clear();
    m_pool->waitForDone();
}

// ---------------------------------------------------------------------------

void PicturePicker::ask(const Subject &subject, const QRect &beside)
{
    auto *before = new Dissolve(parentWidget());
    m_subject = subject;
    m_beside = beside;
    m_own->setVisible(subject.hasOwn && !subject.usesOwn);
    m_none->setVisible(subject.hasAny);
    m_field->setText(PictureSearch::wordsOf(subject.title));
    place();
    QWidget::show();
    raise();
    m_field->setFocus(Qt::OtherFocusReason);
    m_field->selectAll();
    before->start(150);
    search(m_field->text());
}

void PicturePicker::dismiss()
{
    if (!isVisible()) {
        return;
    }
    auto *before = new Dissolve(parentWidget());
    m_search->stop();
    hide();
    clearCells();
    window()->setFocus();
    before->start(130);
}

void PicturePicker::clearCells()
{
    ++m_round;
    for (Cell *cell : std::as_const(m_cells)) {
        cell->hide();
        cell->deleteLater(); // it may be the one that has been pressed
    }
    m_cells.clear();
    m_bytes.clear();
}

void PicturePicker::search(const QString &words)
{
    clearCells();
    if (words.trimmed().isEmpty()) {
        m_search->stop();
        setStatus(tr("Type what should be on it"));
        return;
    }
    setStatus(tr("Searching…"));
    m_search->search(words);
}

void PicturePicker::showHits(const QList<PictureSearch::Hit> &hits)
{
    clearCells();
    for (const PictureSearch::Hit &hit : hits) {
        auto *cell = new Cell(hit, m_wall);
        connect(cell, &QAbstractButton::clicked, this, [this, cell] {
            // One that has not come yet is not a picture yet.
            if (const QByteArray bytes = m_bytes.value(cell->hit.url); !bytes.isEmpty()) {
                dismiss();
                Q_EMIT chosen(m_subject.sound, bytes);
            }
        });
        cell->show();
        m_cells.append(cell);
    }
    setStatus(hits.isEmpty() ? tr("Nothing found. Try another word") : QString());
    m_scroll->verticalScrollBar()->setValue(0);
    arrangeCells();
}

void PicturePicker::setStatus(const QString &text)
{
    m_status->setText(text);
    m_status->setVisible(!text.isEmpty());
    m_scroll->setVisible(text.isEmpty());
}

// ---------------------------------------------------------------------------

QRect PicturePicker::card() const
{
    const int wide = std::min(620, width() - 24);
    const int tall = std::min(540, height() - 24);
    const int room = m_beside.left() - 14 - wide;
    if (m_beside.isValid() && room >= 12) {
        return {room, std::clamp(m_beside.center().y() - tall / 2, 12, height() - tall - 12), wide, tall};
    }
    return {(width() - wide) / 2, (height() - tall) / 2, wide, tall};
}

void PicturePicker::place()
{
    setGeometry(parentWidget()->rect());
    const QRect box = card().adjusted(kEdge, 0, -kEdge, 0);
    m_close->resize(m_close->sizeHint());
    m_close->move(box.right() - m_close->width() + 5, box.top() + 11);
    int y = box.top() + 56;
    // As many in a line as fit; in a narrow window the last goes under the first.
    int x = box.left();
    for (Button *button : {m_own, m_disk, m_none}) {
        if (!button->isVisibleTo(this)) {
            continue;
        }
        button->resize(button->sizeHint());
        if (x > box.left() && x + button->width() > box.right() + 1) {
            x = box.left();
            y += button->height() + kGap;
        }
        button->move(x, y);
        x += button->width() + kGap;
    }
    y += m_disk->height() + 14;
    m_field->setGeometry(box.left(), y, box.width(), 40);
    y += 40 + 12;
    const QRect rest(box.left(), y, box.width() + kEdge - 4, card().bottom() - 14 - y);
    m_scroll->setGeometry(rest);
    m_status->setGeometry(rest.adjusted(10, 0, -24, -10));
    arrangeCells();
}

void PicturePicker::arrangeCells()
{
    const int wide = m_field->width();
    const int columns = std::max(2, (wide + kGap) / (kLeastCell + kGap));
    const int cell = (wide - kGap * (columns - 1)) / columns;
    const int tall = cell * 2 / 3;
    for (int i = 0; i < m_cells.size(); ++i) {
        m_cells.at(i)->setGeometry(i % columns * (cell + kGap), i / columns * (tall + kGap), cell, tall);
    }
    const auto rows = (int(m_cells.size()) + columns - 1) / columns;
    m_wall->resize(wide, std::max(1, rows * (tall + kGap) - kGap));
    fetchSeen();
}

void PicturePicker::fetchSeen()
{
    if (!isVisible()) {
        return;
    }
    const int top = m_scroll->verticalScrollBar()->value();
    const QRect seen(0, top - 40, m_scroll->width(), m_scroll->height() + 200);
    for (Cell *cell : std::as_const(m_cells)) {
        if (!cell->asked && cell->geometry().intersects(seen)) {
            cell->asked = true;
            m_search->fetch(cell->hit.url);
        }
    }
}

// ---------------------------------------------------------------------------

bool PicturePicker::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::Resize && isVisible()) {
        place();
    }
    return QWidget::eventFilter(watched, event);
}

void PicturePicker::mousePressEvent(QMouseEvent *event)
{
    if (!card().contains(event->pos())) {
        dismiss();
    }
}

void PicturePicker::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        dismiss();
    }
    event->accept(); // a letter or a space here is not meant for the sounds
}

void PicturePicker::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const Look &l = Theme::now();
    painter.fillRect(rect(), QColor(0, 0, 0, l.dark ? 110 : 60));
    const QRectF box = card();
    for (int i = 5; i > 0; --i) {
        Draw::round(painter, box.adjusted(-i * 3, -i * 2, i * 3, i * 4), 12 + i * 3, QColor(0, 0, 0, 14));
    }
    Draw::round(painter, box, 12, l.popup);
    Draw::outline(painter, box, 12, l.line, 1);
    const QFont font = Theme::title(20);
    painter.setFont(font);
    painter.setPen(l.text);
    const QRect head(int(box.left()) + kEdge, int(box.top()) + 14, int(box.width()) - kEdge * 2 - 44, 30);
    painter.drawText(head, int(Qt::AlignLeft | Qt::AlignVCenter) | Qt::TextSingleLine,
                     QFontMetrics(font).elidedText(tr("A picture for \"%1\"").arg(m_subject.title), Qt::ElideRight, head.width()));
}

} // namespace sp
