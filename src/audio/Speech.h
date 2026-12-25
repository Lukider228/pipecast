#pragma once

#include <QObject>
#include <QString>

class QProcess;

namespace sp {

/// Speech synthesis through an external engine.
///
/// The engine is not hard-wired: the class finds the best of the installed
/// ones itself. That way a person can improve the quality of the voice
/// without rebuilding anything — install RHVoice, and the next run speaks
/// with it.
///
/// The result is an ordinary WAV in a temporary file. From there it goes
/// through the same decoder and the same playback engine as the sounds:
/// which means the separate volumes work, and the self-monitoring, and the
/// red button, and none of it had to be written again.
class Speech : public QObject {
    Q_OBJECT

public:
    explicit Speech(QObject *parent = nullptr);
    ~Speech() override;

    /// Whether there is anything to speak with. By the list of voices
    /// rather than by one global engine: SAM lives in ~/.local/bin and is
    /// an engine of its own, and a global check declared the whole feature
    /// missing whenever espeak was not installed.
    bool isAvailable() const { return !m_voices.isEmpty(); }

    /// The name of the engine that was found — shown in the interface so
    /// it is clear whose voice is speaking and what could be improved.
    QString engineName() const { return m_engineName; }

    /// A ready-made voice: an engine plus a set of parameters for a
    /// character.
    struct Voice {
        QString id;        ///< the key for the settings
        QString label;     ///< what shows up in the list
        QString engine;    ///< "espeak" or "rhvoice"
        QString variant;   ///< an espeak voice variant or an RHVoice profile
        int     pitch = 50;
        int     rateShift = 0; ///< an adjustment to the overall rate, words/min
        /// Volume levelling. The engines put out noticeably different
        /// levels, and without an adjustment switching voices would change
        /// the volume on the air.
        float   gain = 1.0f;
    };

    /// The voices available right now. The chosen one comes first.
    QList<Voice> voices() const;

    void setVoice(const QString &id);
    QString currentVoiceId() const { return m_voiceId; }

    /// The volume adjustment of the chosen voice.
    float currentVoiceGain() const;

    /// Advice on installing a better voice, if only the fallback is there.
    QString upgradeHint() const;
    /// Whether that advice has anything to offer.
    bool canSoundBetter() const;

    /// Synthesise a phrase. The result arrives as a ready() signal.
    ///
    /// The same phrase again is ready at once: it is lying there from the last
    /// time. One that is still being made is waited for, not begun anew, or
    /// somebody hammering on Enter would hear nothing at all.
    ///
    /// `afterOthers`: a phrase that is still being made is finished first, and
    /// this one follows. Otherwise it takes its place.
    void say(const QString &text, bool afterOthers = false);

    /// Interrupt the synthesis if it is still running.
    void cancel();

    /// The speech rate in words per minute.
    void setRate(int wordsPerMinute) { m_rate = wordsPerMinute; }

Q_SIGNALS:
    /// The path to the finished WAV. The file is temporary: it goes when a few
    /// dozen more phrases have been said, or with the program.
    void ready(const QString &wavPath, const QString &phrase);
    void failed(const QString &reason);

private:
    void detectEngine();
    static bool hasRHVoiceVoices();

    QProcess *m_process = nullptr;
    QString   m_engine;      ///< the path to the executable
    /// The synthesis is being stopped by us, so it did not fail.
    bool      m_cancelling = false;
    /// The program speaking the current phrase, for error messages.
    QString   m_speaking;
    QString   m_engineName;  ///< the human-readable name
    QString   m_base;        ///< what the files are called, up to the number
    int       m_count = 0;
    QStringList m_files;     ///< the last few, the freshest last
    QString   m_outputPath;
    /// What the file holds, or is about to: the voice, the rate and the text.
    QString   m_made;
    QString   m_phrase;      ///< the text of it
    QStringList m_next;      ///< asked for while another one was being made
    /// RHVoice is there but has no voices — we say so separately, or a
    /// person sees a working engine that stays silent.
    bool      m_rhvoiceWithoutVoices = false;
    int       m_rate = 135;
    QString   m_voiceId;
    QList<Voice> m_voices;
    void buildVoiceList();
};

} // namespace sp
