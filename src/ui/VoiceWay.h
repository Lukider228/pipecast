#pragma once

#include "audio/VirtualMic.h"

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

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString            m_source;
    VirtualMic::Status m_status = VirtualMic::Status::Unknown;
};

} // namespace sp
