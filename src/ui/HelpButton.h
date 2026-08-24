#pragma once

#include <QApplication>
#include <QCursor>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QGroupBox>
#include <QLabel>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QScreen>
#include <QToolButton>

namespace sp {

/// A help window that closes at any touch.
///
/// Relying on Qt::Popup's built-in behaviour did not work out: clicks
/// inside the application did not dismiss it, and the help had to be
/// cleared by clicking somewhere outside the window entirely. Now the
/// closing is explicit — on any mouse press and any key.
class HelpPopup : public QLabel {
public:
    using QLabel::QLabel;

protected:
    void mousePressEvent(QMouseEvent *) override { close(); }
    void keyPressEvent(QKeyEvent *) override     { close(); }
};

inline void showHelpPopup(const QString &text, QWidget *anchor)
{
    auto *popup = new HelpPopup(text, nullptr, Qt::Popup);
    popup->setAttribute(Qt::WA_DeleteOnClose);
    popup->setWordWrap(true);
    popup->setMargin(10);
    popup->setMaximumWidth(420);
    popup->setFrameShape(QFrame::StyledPanel);
    popup->setFocusPolicy(Qt::StrongFocus);
    popup->setBackgroundRole(QPalette::ToolTipBase);
    popup->setForegroundRole(QPalette::ToolTipText);
    popup->setAutoFillBackground(true);
    popup->adjustSize();

    // Appear below the button rather than under the cursor: that way the
    // text does not jump about and does not end up under your own hand.
    QPoint pos = anchor ? anchor->mapToGlobal(QPoint(0, anchor->height() + 4))
                        : QCursor::pos();

    // Do not run off the edge of the screen — the end of the paragraph
    // would be beyond it.
    if (QScreen *screen = QGuiApplication::screenAt(pos)) {
        const QRect area = screen->availableGeometry();
        pos.setX(qBound(area.left(), pos.x(), area.right() - popup->width()));
        pos.setY(qBound(area.top(), pos.y(), area.bottom() - popup->height()));
    }

    popup->move(pos);
    popup->show();
    // The focus is needed for the keyboard to arrive: without it Esc would
    // close the wrong thing.
    popup->setFocus();
}

/// A question-mark button that keeps an explanation out of sight.
///
/// The explanations used to hang in the window as grey text. For someone
/// working it out for the first time that is help; for someone who has
/// already understood it, it is noise that gets read every time and takes
/// up room. The button gives the text only to whoever came looking for it.
///
/// It shows a window of its own rather than a QToolTip. QToolTip puts
/// itself out on a timer computed from the length of the text, and a
/// paragraph would vanish before it had been read to the end. Here the
/// window stays until you click elsewhere or press Esc — you can read for
/// as long as you like.
///
/// The button assigns no colours of its own and takes no icon from the
/// theme. The first version drew a circle with `color: palette(mid)`, and
/// in a dark theme it matched the background — the button simply could not
/// be seen. A themed icon is no good either: it needs recolouring to match
/// the scheme, and it is just as easy to miss (that already happened with
/// the "cast" icon — Breeze does not have it, and the button came out as
/// an empty rectangle). Plain text is drawn by the system style in
/// ButtonText, and that always lands in the theme.
inline QToolButton *helpButton(const QString &text, QWidget *parent)
{
    auto *button = new QToolButton(parent);
    button->setText(QStringLiteral("?"));
    button->setCursor(Qt::PointingHandCursor);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);
    // There is deliberately no hover tooltip: it would fade out on the
    // very timer we are getting away from. A question mark under a hand
    // cursor already reads as "press me".
    button->setToolTip(QCoreApplication::translate("HelpButton", "Explanation"));

    QObject::connect(button, &QToolButton::clicked, button, [button, text] {
        showHelpPopup(text, button);
    });

    return button;
}

/// A settings section with a question mark in its top right corner.
///
/// The explanation is about the whole section rather than one line inside
/// it, and hanging it on a single thing within would be a lie. Nor can the
/// question mark stand on its own in the middle of an empty row: with
/// nothing to anchor it, it reads as a stray symbol. A spot by the title
/// is the only place where it is visible that it covers the whole section.
class HelpGroupBox : public QGroupBox {
public:
    HelpGroupBox(const QString &title, const QString &help, QWidget *parent = nullptr)
        : QGroupBox(title, parent)
        , m_help(helpButton(help, this))
    {
        m_help->raise();
    }

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QGroupBox::resizeEvent(event);

        // Put the button on the title line, by the right edge of the frame.
        const int side = m_help->sizeHint().height();
        m_help->resize(side, side);
        m_help->move(width() - side - 8, 0);
    }

private:
    QToolButton *m_help = nullptr;
};

} // namespace sp
