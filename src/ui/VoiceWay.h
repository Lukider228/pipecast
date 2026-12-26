#pragma once

#include "audio/VirtualMic.h"
#include "ui/Motion.h"

#include <QWidget>

namespace sp {

/// The way of the voice, drawn: from the microphone through Pipecast to whoever
/// is listening.
///
/// Three paragraphs used to say this, and nobody could make them out. Where the
/// way is broken it is seen to be, and in which place.
class VoiceWay : public QWidget {
public:
    explicit VoiceWay(QWidget *parent = nullptr);

    void setSource(const QString &name);
    void setStatus(VirtualMic::Status status);
    /// Who has taken it for a microphone, by name.
    void setListeners(const QStringList &names);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString            m_source;
    QStringList        m_listeners;
    VirtualMic::Status m_status = VirtualMic::Status::Unknown;
    /// How far each part of the way is open. It is seen to open.
    Motion m_voice{this, 420};
    Motion m_sound{this, 420};
    Motion m_heard{this, 260};
};

} // namespace sp
