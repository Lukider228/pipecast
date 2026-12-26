#include "ui/SpeechPage.h"

#include "audio/Speech.h"
#include "core/Settings.h"
#include "ui/Controls.h"
#include "ui/Theme.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QVBoxLayout>

#include <cmath>

namespace sp {
namespace {

constexpr int kKept = 30;
constexpr const char *kMoreVoices = "more";

struct Rate { const char *label; int wordsPerMinute; };
const Rate kRates[] = {
    {QT_TRANSLATE_NOOP("sp::SpeechPage", "Very slow"), 95},
    {QT_TRANSLATE_NOOP("sp::SpeechPage", "Slow"),      115},
    {QT_TRANSLATE_NOOP("sp::SpeechPage", "Normal"),    135},
    {QT_TRANSLATE_NOOP("sp::SpeechPage", "Fast"),      165},
    {QT_TRANSLATE_NOOP("sp::SpeechPage", "Very fast"), 200},
};

/// One phrase already said. Pressing it says it again.
class PhraseBubble : public QAbstractButton {
public:
    explicit PhraseBubble(const QString &phrase, QWidget *parent) : QAbstractButton(parent)
    {
        setText(phrase);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setToolTip(QCoreApplication::translate("sp::SpeechPage", "Say it again"));
    }
    QSize fit(int room) const
    {
        const QRect box = QFontMetrics(Theme::text(17)).boundingRect(
            QRect(0, 0, room - 32, 10000), Qt::TextWordWrap, text());
        return {box.width() + 32, std::max(40, box.height() + 18)};
    }
    Motion lit{this, 150};
    Motion shown{this, 200};
    /// The colour runs through the words as they are said.
    void setDone(qreal done)
    {
        if (int(done * width()) != int(m_done * width())) {
            m_done = done;
            update();
        }
    }

protected:
    void enterEvent(QEnterEvent *event) override { m_hover.to(1); QAbstractButton::enterEvent(event); }
    void leaveEvent(QEvent *event) override { m_hover.to(0); QAbstractButton::leaveEvent(event); }
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setOpacity(shown.value());
        painter.translate(0, (1 - shown.value()) * 12);
        const Look &l = Theme::now();
        const auto words = [&](const QColor &ink) {
            painter.setFont(Theme::text(17));
            painter.setPen(ink);
            painter.drawText(rect().adjusted(16, 0, -14, 0),
                             int(Qt::AlignLeft | Qt::AlignVCenter) | Qt::TextWordWrap, text());
        };
        const QColor idle = Theme::mix(l.tile, l.hover, m_hover.value());
        // What is still to be said is lit as well, only less.
        Draw::round(painter, rect(), 8, Theme::accentFill(rect(), [&](const QColor &colour) {
            return Theme::mix(idle, colour, lit.value() * 0.22);
        }));
        words(l.text);
        if (lit.value() > 0) {
            painter.save();
            painter.setClipRect(QRectF(0, 0, width() * m_done, height()));
            Draw::round(painter, rect(), 8, Theme::accentFill(rect(), [&](const QColor &colour) {
                return Theme::faded(colour, lit.value());
            }));
            words(Theme::mix(l.text, l.ink, lit.value()));
            painter.restore();
        }
        if (hasFocus()) {
            Draw::focus(painter, rect(), 8);
        }
    }

private:
    Motion m_hover{this};
    qreal  m_done = 0;
};

} // namespace

/// The phrases, the latest one lowest, right above the field it came from.
class PhraseList : public QWidget {
public:
    using QWidget::QWidget;
    std::function<void(const QString &)> onPress;
    QString emptyText;

    void setPhrases(const QStringList &freshestFirst, bool animateLast)
    {
        qDeleteAll(m_bubbles);
        m_bubbles.clear();
        for (auto it = freshestFirst.crbegin(); it != freshestFirst.crend(); ++it) {
            auto *bubble = new PhraseBubble(*it, this);
            connect(bubble, &QAbstractButton::clicked, this, [this, phrase = *it] { onPress(phrase); });
            bubble->show();
            bubble->shown.jump(1);
            m_bubbles.append(bubble);
        }
        arrange();
        if (animateLast && !m_bubbles.isEmpty()) {
            m_bubbles.last()->shown.jump(0);
            m_bubbles.last()->shown.to(1);
        }
        setSpeaking(m_speaking);
    }
    void setSpeaking(const QList<SpeechPage::Saying> &phrases)
    {
        m_speaking = phrases;
        for (PhraseBubble *bubble : std::as_const(m_bubbles)) {
            const SpeechPage::Saying *now = nullptr;
            for (const SpeechPage::Saying &one : phrases) {
                now = one.phrase == bubble->text() ? &one : now; // the one begun last
            }
            bubble->lit.to(now ? 1 : 0);
            if (now) {
                bubble->setDone(now->done);
            }
        }
    }
    void setRoom(const QSize &room) { m_room = room; arrange(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        if (m_bubbles.isEmpty()) {
            QPainter painter(this);
            painter.setFont(Theme::text(16));
            painter.setPen(Theme::now().mute);
            painter.drawText(rect().adjusted(40, 0, -40, 0), int(Qt::AlignCenter) | Qt::TextWordWrap,
                             emptyText);
        }
    }

private:
    void arrange()
    {
        if (m_room.isEmpty()) {
            return;
        }
        int height = 0;
        for (const PhraseBubble *bubble : std::as_const(m_bubbles)) {
            height += bubble->fit(m_room.width() * 4 / 5).height() + 6;
        }
        const int whole = std::max(height, m_room.height());
        resize(m_room.width(), whole);
        int y = whole - height;
        for (PhraseBubble *bubble : std::as_const(m_bubbles)) {
            const QSize size = bubble->fit(m_room.width() * 4 / 5);
            bubble->setGeometry(m_room.width() - size.width(), y, size.width(), size.height());
            y += size.height() + 6;
        }
    }

    QList<PhraseBubble *> m_bubbles;
    QList<SpeechPage::Saying> m_speaking;
    QSize   m_room;
};

SpeechPage::SpeechPage(Speech *speech, Settings *settings, QWidget *parent)
    : QWidget(parent)
    , m_speech(speech)
    , m_settings(settings)
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 16);
    root->setSpacing(12);

    auto *top = new QHBoxLayout;
    top->setSpacing(8);
    auto *title = new Label(tr("Speech"), this);
    title->setFont(Theme::title(23));
    top->addWidget(title);
    top->addStretch(1);

    // The characters are put together from espeak's variants; RHVoice's
    // natural voices add themselves to the list if they are installed.
    m_voice = new Choice(tr("Voice"), this);
    for (const Speech::Voice &voice : m_speech->voices()) {
        m_voice->addItem(voice.label, voice.id);
    }
    if (m_voice->count() > 0) {
        m_voice->setCurrentIndex(std::max(0, m_voice->findData(m_settings->speechVoice())));
        m_speech->setVoice(m_voice->currentData().toString());
        if (m_speech->canSoundBetter()) {
            // Where one looks for a better voice is among the voices.
            m_voice->addItem(tr("More voices…"), QString::fromLatin1(kMoreVoices));
        }
    }
    m_chosenVoice = m_voice->currentIndex();
    connect(m_voice, &QComboBox::activated, this, [this](int index) {
        const QString id = m_voice->itemData(index).toString();
        if (id == QLatin1String(kMoreVoices)) {
            m_voice->setCurrentIndex(m_chosenVoice);
            QMessageBox box(QMessageBox::Information, tr("More voices"), m_speech->upgradeHint(),
                            QMessageBox::Ok, this);
            box.setTextInteractionFlags(Qt::TextSelectableByMouse); // there is a command to copy
            box.exec();
            return;
        }
        m_chosenVoice = index;
        m_speech->setVoice(id);
        m_settings->setSpeechVoice(id);
    });
    top->addWidget(m_voice);

    m_rate = new Choice(tr("Rate"), this);
    int nearest = 0;
    for (const Rate &rate : kRates) {
        m_rate->addItem(tr(rate.label), rate.wordsPerMinute);
        const int index = m_rate->count() - 1;
        if (std::abs(rate.wordsPerMinute - m_settings->speechRate())
            < std::abs(m_rate->itemData(nearest).toInt() - m_settings->speechRate())) {
            nearest = index;
        }
    }
    m_rate->setCurrentIndex(nearest);
    m_speech->setRate(m_rate->currentData().toInt());
    connect(m_rate, &QComboBox::currentIndexChanged, this, [this] {
        const int rate = m_rate->currentData().toInt();
        m_speech->setRate(rate);
        m_settings->setSpeechRate(rate);
    });
    top->addWidget(m_rate);
    root->addLayout(top);

    m_scroll = new QScrollArea(this);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->viewport()->installEventFilter(this);
    m_list = new PhraseList(m_scroll);
    m_list->onPress = [this](const QString &phrase) { say(phrase); };
    m_list->emptyText = m_speech->isAvailable()
        ? tr("What you say stays here, to be said again") : m_speech->upgradeHint();
    m_scroll->setWidget(m_list);
    root->addWidget(m_scroll, 1);

    auto *bottom = new QHBoxLayout;
    bottom->setSpacing(10);
    m_input = new QLineEdit(this);
    m_input->setFixedHeight(50);
    m_input->setFont(Theme::text(17));
    m_input->setAccessibleName(tr("What to say"));
    m_input->installEventFilter(this);
    m_input->setToolTip(tr("Enter once more says it again"));
    connect(m_input, &QLineEdit::returnPressed, this, [this] { say(m_input->text()); });
    // The moment a person starts typing themselves, stepping through the
    // history ends: the next "up" gives the freshest phrase rather than
    // carrying on from the middle of the list.
    connect(m_input, &QLineEdit::textEdited, this, [this] {
        m_historyPos = -1;
        m_draft.clear();
    });
    bottom->addWidget(m_input, 1);
    m_button = new Button(tr("Say"), this, Button::Kind::Solid);
    m_button->setHeight(50);
    m_button->setPixelSize(17);
    connect(m_button, &QAbstractButton::clicked, this, [this] { say(m_input->text()); });
    bottom->addWidget(m_button);
    root->addLayout(bottom);

    const bool can = m_speech->isAvailable();
    m_input->setPlaceholderText(can ? tr("Write a phrase and press Enter")
                                    : tr("No speech synthesis is installed"));
    for (QWidget *w : {static_cast<QWidget *>(m_input), static_cast<QWidget *>(m_button),
                       static_cast<QWidget *>(m_voice), static_cast<QWidget *>(m_rate)}) {
        w->setEnabled(can);
    }

    m_history = m_settings->speechHistory();
    m_list->setPhrases(m_history, false);
}

void SpeechPage::takeFocus() { m_input->setFocus(); }
void SpeechPage::setSpeaking(const QList<Saying> &phrases) { m_list->setSpeaking(phrases); }

void SpeechPage::say(const QString &text)
{
    const QString phrase = text.trimmed();
    if (phrase.isEmpty() || !m_speech->isAvailable()) {
        return;
    }
    // The freshest on top, and repeats do not breed.
    const bool same = !m_history.isEmpty() && m_history.first() == phrase;
    m_history.removeAll(phrase);
    m_history.prepend(phrase);
    while (m_history.size() > kKept) {
        m_history.removeLast();
    }
    m_settings->setSpeechHistory(m_history);
    m_historyPos = -1;
    m_draft.clear();
    // It stays in the field, selected: Enter says it again, as often as one
    // likes, and the first letter of another phrase takes its place. It used to
    // be cleared, and to repeat a phrase one had to go for it with the mouse.
    m_input->setText(phrase);
    m_input->selectAll();
    m_input->setFocus();
    if (!same) {
        // Not from inside the press: the pressed bubble is one of those that
        // are about to be replaced.
        QTimer::singleShot(0, this, [this] {
            m_list->setPhrases(m_history, true);
            m_scroll->verticalScrollBar()->setValue(m_scroll->verticalScrollBar()->maximum());
        });
    }
    Q_EMIT saying(phrase);
    m_speech->say(phrase, !m_settings->singleSoundMode());
}

bool SpeechPage::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_scroll->viewport() && event->type() == QEvent::Resize) {
        m_list->setRoom(m_scroll->viewport()->size());
        m_scroll->verticalScrollBar()->setValue(m_scroll->verticalScrollBar()->maximum());
    }
    if (watched == m_input && event->type() == QEvent::KeyPress) {
        const auto *press = static_cast<QKeyEvent *>(event);
        if ((press->key() == Qt::Key_Return || press->key() == Qt::Key_Enter) && press->isAutoRepeat()) {
            return true; // held down, not pressed again
        }
    }
    if (watched == m_input && event->type() == QEvent::KeyPress && !m_history.isEmpty()) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Up) {
            if (m_historyPos < 0) {
                m_draft = m_input->text(); // so there is something to come back to
            }
            m_historyPos = std::min<int>(m_historyPos + 1, int(m_history.size()) - 1);
            m_input->setText(m_history.at(m_historyPos));
            m_input->end(false);
            return true;
        }
        if (key == Qt::Key_Down && m_historyPos >= 0) {
            --m_historyPos;
            m_input->setText(m_historyPos < 0 ? m_draft : m_history.at(m_historyPos));
            // To the end rather than selected: a phrase is usually added to,
            // and the first letter would otherwise wipe it.
            m_input->end(false);
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace sp
