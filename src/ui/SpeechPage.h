#pragma once

#include <QStringList>
#include <QWidget>

class QLineEdit;
class QScrollArea;

namespace sp {

class Button;
class Choice;
class Label;
class PhraseList;
class Settings;
class Speech;

/// Speaking through the microphone when one cannot speak.
///
/// Built like a chat, because that is how it is used: one phrase after
/// another, and half of them have been said before.
class SpeechPage : public QWidget {
    Q_OBJECT

public:
    SpeechPage(Speech *speech, Settings *settings, QWidget *parent = nullptr);

    /// Put the cursor into the field.
    void takeFocus();
    /// A phrase being spoken, and how much of it has been, 0…1.
    struct Saying { QString phrase; qreal done = 0; };
    /// Several of them when they may overlap.
    void setSpeaking(const QList<Saying> &phrases);

Q_SIGNALS:
    /// A phrase has been sent off; the synthesiser is working on it.
    void saying(const QString &phrase);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void say(const QString &text);

    Speech     *m_speech = nullptr;
    Settings   *m_settings = nullptr;
    Choice     *m_voice = nullptr;
    int          m_chosenVoice = 0;
    Choice     *m_rate = nullptr;
    PhraseList *m_list = nullptr;
    QScrollArea *m_scroll = nullptr;
    QLineEdit  *m_input = nullptr;
    Button     *m_button = nullptr;

    /// The freshest first, as in a command line.
    QStringList m_history;
    /// While stepping through it with the arrows; −1 means the field holds
    /// something new.
    int         m_historyPos = -1;
    /// What had been typed before the history was reached for. It comes back
    /// with the down arrow: otherwise an unspoken phrase would vanish at one
    /// accidental press.
    QString     m_draft;
};

} // namespace sp
