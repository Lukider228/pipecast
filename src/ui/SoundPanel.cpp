#include "ui/SoundPanel.h"

#include "ui/Controls.h"
#include "ui/Pictures.h"
#include "ui/Theme.h"
#include "ui/TimeFormat.h"

#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSignalBlocker>

#include <algorithm>

namespace sp {
namespace {
constexpr int kEdge = 18;
constexpr int kCover = 156;
} // namespace

SoundPanel::SoundPanel(QWidget *parent)
    : QWidget(parent)
{
    setFixedWidth(kWidth);
    setMouseTracking(true);

    m_rename = new Button(Icon::Pen, tr("Rename"), this);
    m_rename->setHeight(32);
    connect(m_rename, &QAbstractButton::clicked, this, &SoundPanel::beginRename);

    m_listen = new Button(tr("Listen alone"), this, Button::Kind::Tile);
    m_listen->setIcon(Icon::Ear);
    m_listen->setToolTip(tr("In your headphones only, the others do not hear it"));
    connect(m_listen, &QAbstractButton::clicked, this, &SoundPanel::listenRequested);

    m_gain = new Slider(0, 200, 100, tr("The volume of this sound"), this);
    connect(m_gain, &QAbstractSlider::valueChanged, this, [this](int percent) {
        m_shown.gainPercent = percent;
        update();
        Q_EMIT gainChanged(percent);
    });

    m_key = new KeyButton(this);
    connect(m_key, &QAbstractButton::clicked, this, &SoundPanel::keyRequested);
    m_noKey = new Button(Icon::Close, tr("Take the key away"), this);
    m_noKey->setHeight(34);
    connect(m_noKey, &QAbstractButton::clicked, this, &SoundPanel::keyCleared);

    m_category = new Choice(tr("Category"), this);
    connect(m_category, &QComboBox::activated, this,
            [this] { Q_EMIT categoryChosen(m_category->currentText()); });

    m_choosePicture = new Button(tr("Picture…"), this);
    m_choosePicture->setIcon(Icon::Picture);
    connect(m_choosePicture, &QAbstractButton::clicked, this, &SoundPanel::pictureRequested);
    m_noPicture = new Button(Icon::Close, tr("Take the picture away"), this);
    connect(m_noPicture, &QAbstractButton::clicked, this, &SoundPanel::pictureCleared);
    m_file = new Button(tr("Show the file"), this);
    m_file->setIcon(Icon::Folder);
    connect(m_file, &QAbstractButton::clicked, this, &SoundPanel::fileRequested);
    m_trash = new Button(Icon::Trash, tr("Move to the trash"), this, Button::Kind::Tile);
    connect(m_trash, &QAbstractButton::clicked, this, &SoundPanel::trashRequested);

    m_edit = new QLineEdit(this);
    m_edit->hide();
    m_edit->installEventFilter(this);
    m_edit->setAccessibleName(tr("The name of the sound"));
    connect(&Pictures::shelf(), &Pictures::ready, this, [this](const QString &file) {
        if (file == m_shown.imagePath) {
            fetchPicture();
        }
    });
    present({});
}

void SoundPanel::setCategories(const QStringList &categories)
{
    const QSignalBlocker blocker(m_category);
    m_category->clear();
    m_category->addItems(categories);
    m_category->setCurrentIndex(m_category->findText(m_shown.category));
}

void SoundPanel::present(const Shown &shown)
{
    if (m_shown == shown && !m_shown.path.isEmpty()) {
        return;
    }
    const Shown before = m_shown;
    m_shown = shown;
    if (before.path != shown.path || before.title != shown.title) {
        endRename(false);
    }
    if (before.imagePath != shown.imagePath) {
        fetchPicture();
    }
    {
        const QSignalBlocker blocker(m_gain);
        m_gain->setValue(shown.gainPercent);
    }
    m_key->setKey(shown.key);
    {
        const QSignalBlocker blocker(m_category);
        m_category->setCurrentIndex(m_category->findText(shown.category));
    }
    m_listen->setText(shown.onlyMe ? tr("Stop") : tr("Listen alone"));
    m_listen->setIcon(shown.onlyMe ? Icon::Stop : Icon::Ear);

    const bool any = !shown.path.isEmpty();
    for (QWidget *w : {static_cast<QWidget *>(m_rename), static_cast<QWidget *>(m_listen),
                       static_cast<QWidget *>(m_gain), static_cast<QWidget *>(m_key),
                       static_cast<QWidget *>(m_category), static_cast<QWidget *>(m_choosePicture),
                       static_cast<QWidget *>(m_file), static_cast<QWidget *>(m_trash)}) {
        w->setVisible(any);
    }
    m_noKey->setVisible(any && !shown.key.isEmpty());
    m_noPicture->setVisible(any && !shown.imagePath.isEmpty());
    arrange();
}

// ---------------------------------------------------------------------------

void SoundPanel::fetchPicture()
{
    m_picture = Pictures::shelf().get(m_shown.imagePath, cover().size() * devicePixelRatioF());
    update(cover());
}

QRect SoundPanel::cover() const { return {kEdge, 16, width() - kEdge * 2, kCover}; }

QRect SoundPanel::nameRect() const
{
    return {kEdge, cover().bottom() + 13, width() - kEdge * 2 - 36, 54};
}

void SoundPanel::resizeEvent(QResizeEvent *) { arrange(); }

void SoundPanel::arrange()
{
    const int wide = width() - kEdge * 2;
    const int right = width() - kEdge;
    // The name has room for two lines whether it takes them or not. What follows
    // used to move up to a short one, and from sound to sound everything below
    // went up and down under the hand.
    const QRect name = nameRect();
    const int lines = QFontMetrics(Theme::title(22)).boundingRect(
        QRect(0, 0, name.width(), 200), Qt::TextWordWrap | Qt::TextWrapAnywhere, m_shown.title).height() > 34 ? 2 : 1;
    m_nameBottom = name.top() + lines * 26;
    m_rename->move(right - 32, name.top() - 3);
    int y = name.top() + 2 * 26 + 34;
    m_listen->setGeometry(kEdge, y, wide, 40);
    y += 40 + 18;
    m_gain->setGeometry(kEdge, y + 22, wide - 52, 26); // its caption stands above it
    y += 22 + 26 + 16;
    const int keyWide = std::min(m_key->sizeHint().width(), 150);
    const int clear = m_noKey->isVisibleTo(this) ? 36 : 0;
    m_key->setGeometry(right - keyWide - clear, y, keyWide, 34);
    m_noKey->move(right - 32, y);
    y += 34 + 10;
    const int choice = std::min(170, m_category->sizeHint().width());
    m_category->setGeometry(right - choice, y, choice, 38);
    y += 38 + 22;
    const int picture = wide - (m_noPicture->isVisibleTo(this) ? 44 : 0);
    m_choosePicture->setGeometry(kEdge, y, picture, 40);
    m_noPicture->move(right - 40, y);
    y += 46;
    m_file->setGeometry(kEdge, y, wide - 46, 40);
    m_trash->setGeometry(right - 40, y, 40, 40);
    if (m_edit->isVisibleTo(this)) {
        m_edit->setGeometry(kEdge - 4, name.top() - 6, wide + 8, 38);
    }
    update();
}

void SoundPanel::paintCover(QPainter &painter)
{
    const Look &l = Theme::now();
    const QRect box = cover();
    QPainterPath shape;
    shape.addRoundedRect(box, 10, 10);
    painter.save();
    painter.setClipPath(shape);
    if (!m_picture.isNull()) {
        Pictures::paint(painter, box, m_picture);
    } else {
        // Without a picture it is shown by what it is: its own wave, in the
        // colour of its category.
        const QColor colour = Theme::hue(m_shown.hue);
        QLinearGradient ground(box.topLeft(), box.bottomRight());
        ground.setColorAt(0, Theme::mix(l.tile, colour, 0.34));
        ground.setColorAt(1, Theme::mix(l.tile, colour, 0.10));
        painter.fillRect(box, ground);
        if (m_shown.wave) {
            constexpr int step = 6;
            const int bars = (box.width() - 36) / step;
            const qreal middle = box.top() + box.height() / 2.0;
            for (int i = 0; i < bars; ++i) {
                const int from = i * WaveThumb::kBins / bars;
                const int to = std::max(from + 1, (i + 1) * WaveThumb::kBins / bars);
                int top = 0;
                for (int bin = from; bin < to; ++bin) {
                    top = std::max(top, int(m_shown.wave->level[size_t(bin)]));
                }
                const qreal reach = std::max(1.5, std::min(1.0, top / 255.0 * (Theme::nuclear() ? 6 : 1)) * (box.height() / 2.0 - 20));
                Draw::round(painter, QRectF(box.left() + 18 + i * step, middle - reach, 3.4, reach * 2), 1.7, colour);
            }
        }
    }
    painter.restore();
}

void SoundPanel::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    const Look &l = Theme::now();
    painter.fillRect(rect(), l.side);
    painter.fillRect(QRect(0, 0, 1, height()), l.line);

    if (m_shown.path.isEmpty()) {
        Icons::paint(painter, Icon::Note, QRectF(width() / 2.0 - 24, height() / 2.0 - 74, 48, 48), l.groove);
        painter.setFont(Theme::text(16));
        painter.setPen(l.mute);
        painter.drawText(QRect(kEdge + 16, height() / 2 - 14, width() - (kEdge + 16) * 2, 80),
                         int(Qt::AlignHCenter | Qt::AlignTop) | Qt::TextWordWrap,
                         tr("Press a sound, and everything about it will be here"));
        return;
    }

    paintCover(painter);
    if (!m_edit->isVisibleTo(this)) {
        Draw::text(painter, nameRect(), m_shown.title, Theme::title(22), l.text, 2);
    }
    QFont small = Theme::text(15);
    small.setFeature("tnum", 1);
    painter.setFont(small);
    painter.setPen(l.mute);
    painter.drawText(QRect(kEdge, m_nameBottom + 3, width() - kEdge * 2, 22), Qt::AlignLeft | Qt::AlignVCenter,
                     formatDuration(m_shown.durationMs));

    painter.drawText(QRect(kEdge, m_gain->y() - 22, 200, 22), Qt::AlignLeft | Qt::AlignVCenter, tr("Volume of this sound"));
    painter.drawText(QRect(kEdge, m_key->y(), 120, m_key->height()), Qt::AlignLeft | Qt::AlignVCenter, tr("Key"));
    painter.drawText(QRect(kEdge, m_category->y(), 120, m_category->height()), Qt::AlignLeft | Qt::AlignVCenter, tr("Category"));
    painter.setPen(l.text);
    painter.drawText(QRect(m_gain->geometry().right(), m_gain->y(), width() - kEdge - m_gain->geometry().right(), m_gain->height()),
                     Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("%1 %").arg(m_shown.gainPercent));
}

// ---------------------------------------------------------------------------
// Renaming in place, by the same rules as in the bar
// ---------------------------------------------------------------------------

void SoundPanel::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (!m_shown.path.isEmpty() && nameRect().contains(event->pos())) {
        beginRename();
    }
}

/// The picture is the largest thing here, and one tries to press it.
void SoundPanel::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && !m_shown.path.isEmpty() && cover().contains(event->pos())) {
        Q_EMIT pictureRequested();
    } else {
        QWidget::mousePressEvent(event);
    }
}

void SoundPanel::mouseMoveEvent(QMouseEvent *event)
{
    setCursor(!m_shown.path.isEmpty() && cover().contains(event->pos()) ? Qt::PointingHandCursor : Qt::ArrowCursor);
}

void SoundPanel::beginRename()
{
    if (m_shown.path.isEmpty()) {
        return;
    }
    m_edit->setText(m_shown.title);
    m_edit->show();
    m_edit->raise();
    arrange();
    m_edit->setFocus();
    m_edit->selectAll();
}

void SoundPanel::endRename(bool keep)
{
    if (!m_edit->isVisible()) {
        return;
    }
    const QString name = m_edit->text().trimmed();
    m_edit->hide();
    update();
    window()->setFocus();
    if (keep && !name.isEmpty() && name != m_shown.title) {
        Q_EMIT renamed(name);
    }
}

bool SoundPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_edit) {
        if (event->type() == QEvent::KeyPress) {
            const int key = static_cast<QKeyEvent *>(event)->key();
            if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Escape) {
                endRename(key != Qt::Key_Escape);
                return true;
            }
        } else if (event->type() == QEvent::FocusOut) {
            endRename(true);
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace sp
