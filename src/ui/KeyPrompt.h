#pragma once

#include "ui/Motion.h"

#include <QElapsedTimer>
#include <QString>
#include <QWidget>

class QVariantAnimation;

namespace sp {

class Button;

/// "Press a key": over the whole window until one has been pressed, or the owner
/// has thought better of it.
///
/// One question for every key, whether it is given in the settings, from the
/// menu of a sound or in the panel beside it. It used to be a button that had
/// changed its caption, and the way out of it was written nowhere: Esc took the
/// question back and closed the settings along with it.
///
/// The service that reads the keyboard and the window learn of a press apart
/// from one another and in either order. Therefore the question goes on holding
/// the keyboard for a moment after it is over, see isOver().
class KeyPrompt : public QWidget {
    Q_OBJECT

public:
    explicit KeyPrompt(QWidget *over);

    /// `now` is the key it has at present, or nothing.
    void ask(const QString &what, const QString &now);
    /// It has been pressed. It is shown for a moment: one sees which it was.
    void answer(const QString &key);
    void dismiss();

    bool isAsking() const { return m_asking; }
    /// Neither being asked nor just finished: the keys are for the others again.
    bool isOver() const { return !m_asking && (!m_ended.isValid() || m_ended.elapsed() > kAfter); }

Q_SIGNALS:
    void cancelled();
    /// Take away the key it has.
    void clearRequested();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    static constexpr int kAfter = 420; ///< milliseconds

    QRect card() const;
    void  end(int afterMs);
    void  place();

    QString            m_what;
    QString            m_now;
    QString            m_pressed;
    Button            *m_clear = nullptr;
    Button            *m_cancel = nullptr;
    QVariantAnimation *m_breath = nullptr;
    QElapsedTimer      m_ended;
    bool               m_asking = false;
    Motion             m_show{this, 190};
    Motion             m_down{this, 90};
};

} // namespace sp
