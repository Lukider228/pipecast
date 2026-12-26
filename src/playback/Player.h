#pragma once

#include "audio/AudioData.h"

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>

class QTimer;

namespace sp {

class AudioEngine;
class DecodeManager;
class Settings;
class SoundLibrary;

/// Everything that is sounding because somebody asked for it.
///
/// The engine takes a sound and gives back a number; it does not say when the
/// sound ended, does not know what it was, and must not be asked more than it
/// can answer from its realtime thread. Keeping count of that used to be the
/// main window's job, mixed in with its buttons, and three bugs came out of
/// it: the last sound to end silenced the others, a preview was never noticed
/// to be over, and a pause survived the sound it belonged to.
class Player : public QObject {
    Q_OBJECT

public:
    enum class Kind {
        Sound,   ///< from the library, for everyone
        Private, ///< from the library, into your own headphones
        Phrase,  ///< synthesised speech
        Catalog, ///< a catalog preview, into your own headphones
    };

    struct Voice {
        quint64      id = 0;
        /// Which start this is, counted here. The engine's own number changes
        /// with every round of a repeat and is zero while there is no sound
        /// system; this one says "somebody has started something new".
        quint64      turn = 0;
        Kind         kind = Kind::Sound;
        QString      path;
        /// What to call it. Empty for a library sound: its name can change
        /// while it plays, and the library knows it better.
        QString      title;
        AudioDataPtr data;
        /// Its own volume, before the overall one and the overdrive.
        float        gain = 1.0f;
        bool         paused = false;

        /// Whether the realtime thread has picked the voice up yet.
        ///
        /// Between play() and the engine's first quantum there is no
        /// position yet, and that used to be taken for "the sound has
        /// finished": it was silenced right after it started. That is where
        /// "pressed it and there is no sound" on roughly every sixth press
        /// came from.
        bool         started = false;
        qint64       startedAt = 0;
        qint64       positionMs = 0;
        /// The same to the point, see follow().
        qreal        exactMs = 0;
        qint64       soughtAt = 0;

        bool isHeardByOthers() const { return kind == Kind::Sound || kind == Kind::Phrase; }
    };

    Player(Settings *settings, SoundLibrary *library, AudioEngine *engine,
           DecodeManager *decoder, QObject *parent = nullptr);

    /// Start a library sound. −1 means from where it is set to begin.
    void play(const QString &path, qint64 positionMs = -1);
    /// The same, but the other end hears nothing.
    void playPrivately(const QString &path, qint64 positionMs = -1);
    void playPhrase(const QString &wav, const QString &phrase, float gain);
    void playFromCatalog(const QString &file, const QString &title, float gain);

    void stopAll();
    void stop(Kind kind);
    /// Every voice playing this file, and nothing else.
    void stopFile(const QString &path);
    void setPaused(const QString &path, bool paused);
    void togglePauseAll();
    void seek(const QString &path, qint64 positionMs);

    /// In order of starting; the last one is the one to show.
    const QList<Voice> &voices() const { return m_voices; }
    const Voice *latest() const { return m_voices.isEmpty() ? nullptr : &m_voices.last(); }
    /// The most recent voice playing this file, or null.
    const Voice *find(const QString &path) const;
    /// Where the other copies of what find() returns are: the same recording,
    /// started earlier and still sounding under it.
    QList<qint64> echoesOf(const QString &path) const;
    /// Whether anybody hears it. Nothing times six is nothing.
    bool isAudible(const Voice &voice) const;
    /// How loud the loudest voice is at this very moment, 0…1, by its own
    /// recording: the volumes do not come into it, unless there is no sound left.
    qreal levelNow() const;
    /// The last `count` samples of everything that is sounding, both channels in
    /// one, the oldest first. Of the recordings again: a sound turned down to
    /// four per cent is still worth looking at. One turned down to nothing is
    /// not. Only the overdrive shows.
    void lastPlayed(float *out, int count) const;
    bool isPlaying() const { return !m_voices.isEmpty(); }

    /// Start a sound over when it ends. Not remembered between runs, for the
    /// same reason as the overdrive: one forgets it is on.
    bool loop() const { return m_loop; }
    void setLoop(bool on);

    /// Everything six times louder than it is set to; whatever does not fit is
    /// clipped by the limiter.
    bool boost() const;
    void setBoost(bool on);

    /// Reread the output volumes from the settings.
    void applyVolumes();
    /// A sound's own volume has changed: let what is playing follow.
    void followGain(const QString &path);
    void setCatalogGain(float gain);

    /// Read the positions now. By itself this is done just often enough to notice
    /// the end of a sound; whoever draws a playhead does it with every frame.
    void step();

    /// Files have been moved by the library.
    void followMoves(const QHash<QString, QString> &moved);

    /// For the tests: whether it is still being woken up.
    bool isAwake() const;

Q_SIGNALS:
    /// Something has started, ended, or been paused.
    void changed();
    /// The positions have moved.
    void moved();
    void failed(const QString &message);

private:
    void start(Voice voice, qint64 positionMs, float gain);
    void repeat(Voice voice);
    float gainFor(const QString &path) const;
    void take(Kind kind);
    void makeRoom();
    bool hasEnded(const Voice &voice) const;
    void follow(Voice &voice, qint64 frame, qreal passedMs) const;
    void wake();

    Settings      *m_settings = nullptr;
    SoundLibrary  *m_library = nullptr;
    AudioEngine   *m_engine = nullptr;
    DecodeManager *m_decoder = nullptr;
    QTimer        *m_tick = nullptr;
    QElapsedTimer  m_sinceStep;

    QList<Voice> m_voices;
    quint64      m_turns = 0;
    bool         m_loop = false;
};

} // namespace sp
