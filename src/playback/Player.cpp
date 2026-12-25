#include "playback/Player.h"

#include "audio/AudioEngine.h"
#include "audio/DecodeManager.h"
#include "core/Settings.h"
#include "core/SoundLibrary.h"

#include <QDateTime>
#include <QFileInfo>
#include <QTimer>

#include <algorithm>

namespace sp {
namespace {

/// One frame at 60 Hz. The playhead crosses the whole window, and at a quarter
/// of this rate it can be seen to hop.
constexpr int kWatchedMs = 16;
/// Nobody is looking: only the end of a sound matters, and a repeat must not
/// leave a hole one can hear.
constexpr int kUnwatchedMs = 60;

/// How long to wait for the realtime thread to pick a voice up before deciding
/// that it never will.
constexpr qint64 kPickUpMs = 1000;

/// How many may sound at once. Below the engine's own limit: those that have
/// just been stopped keep their places until they have faded out.
constexpr qsizetype kMostVoices = kMaxVoices - 8;

} // namespace

Player::Player(Settings *settings, SoundLibrary *library, AudioEngine *engine,
               DecodeManager *decoder, QObject *parent)
    : QObject(parent)
    , m_settings(settings)
    , m_library(library)
    , m_engine(engine)
    , m_decoder(decoder)
    , m_tick(new QTimer(this))
{
    // Deliberately not started: it is set going by the first sound and stops
    // itself after the last one.
    m_tick->setInterval(kUnwatchedMs);
    m_tick->setTimerType(Qt::PreciseTimer);
    connect(m_tick, &QTimer::timeout, this, &Player::onTick);
}

// ---------------------------------------------------------------------------
// Starting
// ---------------------------------------------------------------------------

float Player::gainFor(const QString &path) const
{
    // Under the overdrive a sound's own volume is out of play: it brings loud
    // recordings down to the level of the rest, and the job there is the exact
    // opposite.
    const Sound *sound = m_library->find(path);
    return boost() || !sound ? 1.0f : sound->gain();
}

/// A press is always heard. The engine takes as many voices as it has places
/// for and drops the rest without a word, so with a sound pressed over and over
/// the oldest makes room for the newest.
void Player::makeRoom()
{
    while (m_voices.size() >= kMostVoices) {
        m_engine->stopVoice(m_voices.takeFirst().id);
    }
}

void Player::start(Voice voice, qint64 positionMs, float gain)
{
    makeRoom();
    const bool toMe = !voice.isHeardByOthers();
    voice.id = m_engine->play(voice.data, positionMs * kSampleRate / 1000, gain,
                              toMe ? AudioEngine::ToMonitorOnly : AudioEngine::ToBoth);
    voice.startedAt = QDateTime::currentMSecsSinceEpoch();
    voice.positionMs = positionMs;
    voice.started = false;
    if (voice.turn == 0) {
        voice.turn = ++m_turns;
    }
    m_voices.append(voice);
    wake();
    Q_EMIT changed();
}

/// The next round of a repeat. Not play(): that is somebody pressing a key,
/// and silences whatever else is sounding when one sound at a time is asked
/// for. Nobody has pressed anything here.
void Player::repeat(Voice voice)
{
    if (const Sound *sound = m_library->find(voice.path)) {
        const qint64 from = sound->startPositionMs();
        start(std::move(voice), from, gainFor(sound->path()));
    }
}

void Player::play(const QString &path, qint64 positionMs)
{
    const Sound *sound = m_library->find(path);
    if (!sound) {
        return; // the file is gone while its key stayed
    }

    if (m_settings->singleSoundMode()) {
        m_engine->stopAll();
        m_voices.clear();
    } else {
        // On top of everything, itself included: pressed five times, it is
        // heard five times. It used to start over instead, and its owner took
        // that for the overlap not working. Only one's own preview of this very
        // sound gives way, it is about to be heard anyway.
        for (qsizetype i = m_voices.size() - 1; i >= 0; --i) {
            if (m_voices.at(i).path == path && m_voices.at(i).kind == Kind::Private) {
                m_engine->stopVoice(m_voices.takeAt(i).id);
            }
        }
    }

    Voice voice;
    voice.kind = Kind::Sound;
    voice.path = path;
    voice.data = m_decoder->acquire(path.toStdString());
    start(voice, positionMs >= 0 ? positionMs : sound->startPositionMs(), gainFor(path));
}

void Player::playPrivately(const QString &path, qint64 positionMs)
{
    const Sound *sound = m_library->find(path);
    if (!sound) {
        return;
    }
    // One preview at a time. What the others are hearing goes on: they would
    // notice it stop, and they do not know about the preview.
    take(Kind::Private);
    take(Kind::Catalog);

    Voice voice;
    voice.kind = Kind::Private;
    voice.path = path;
    voice.data = m_decoder->acquire(path.toStdString());
    start(voice, positionMs >= 0 ? positionMs : sound->startPositionMs(), gainFor(path));
}

void Player::playPhrase(const QString &wav, const QString &phrase, float gain)
{
    // A phrase is a sound like any other: alone, or on top of the ones before
    // it.
    if (m_settings->singleSoundMode()) {
        take(Kind::Phrase);
    }

    Voice voice;
    voice.kind = Kind::Phrase;
    voice.path = wav;
    voice.title = phrase;
    voice.data = m_decoder->acquire(wav.toStdString());
    start(voice, 0, gain);
}

void Player::playFromCatalog(const QString &file, const QString &title, float gain)
{
    take(Kind::Private);
    take(Kind::Catalog);

    Voice voice;
    voice.kind = Kind::Catalog;
    voice.path = file;
    voice.title = title;
    voice.data = m_decoder->acquire(file.toStdString());
    start(voice, 0, gain);
}

// ---------------------------------------------------------------------------
// Stopping, pausing, seeking
// ---------------------------------------------------------------------------

void Player::take(Kind kind)
{
    for (qsizetype i = m_voices.size() - 1; i >= 0; --i) {
        if (m_voices.at(i).kind == kind) {
            m_engine->stopVoice(m_voices.takeAt(i).id);
        }
    }
}

void Player::stop(Kind kind)
{
    const qsizetype before = m_voices.size();
    take(kind);
    if (m_voices.size() != before) {
        Q_EMIT changed();
    }
}

void Player::stopFile(const QString &path)
{
    const qsizetype before = m_voices.size();
    for (qsizetype i = m_voices.size() - 1; i >= 0; --i) {
        if (m_voices.at(i).path == path) {
            m_engine->stopVoice(m_voices.takeAt(i).id);
        }
    }
    if (m_voices.size() != before) {
        Q_EMIT changed();
    }
}

void Player::stopAll()
{
    m_engine->stopAll();
    if (!m_voices.isEmpty()) {
        m_voices.clear();
        Q_EMIT changed();
    }
}

void Player::setPaused(const QString &path, bool paused)
{
    bool any = false;
    for (Voice &voice : m_voices) {
        if (voice.path == path && voice.paused != paused) {
            m_engine->setPaused(voice.id, paused);
            voice.paused = paused;
            any = true;
        }
    }
    if (any) {
        wake();
        Q_EMIT changed();
    }
}

void Player::togglePauseAll()
{
    if (m_voices.isEmpty()) {
        return;
    }
    const bool pause = !m_voices.last().paused;
    for (Voice &voice : m_voices) {
        m_engine->setPaused(voice.id, pause);
        voice.paused = pause;
    }
    wake();
    Q_EMIT changed();
}

void Player::seek(const QString &path, qint64 positionMs)
{
    for (qsizetype i = m_voices.size() - 1; i >= 0; --i) {
        Voice &voice = m_voices[i];
        if (voice.path == path) {
            m_engine->seek(voice.id, positionMs * kSampleRate / 1000);
            voice.positionMs = positionMs;
            Q_EMIT moved();
            return;
        }
    }
}

const Player::Voice *Player::find(const QString &path) const
{
    for (qsizetype i = m_voices.size() - 1; i >= 0; --i) {
        if (m_voices.at(i).path == path) {
            return &m_voices.at(i);
        }
    }
    return nullptr;
}

QList<qint64> Player::echoesOf(const QString &path) const
{
    QList<qint64> positions;
    const Voice *top = find(path);
    for (const Voice &voice : m_voices) {
        // By the recording and not only by the name: the file may have been
        // replaced in the meantime, and then the line in the timeline would be
        // drawn over a wave that is not its own.
        if (top && &voice != top && voice.path == path && voice.data == top->data) {
            positions.append(voice.positionMs);
        }
    }
    return positions;
}

qreal Player::levelNow() const
{
    int top = 0;
    for (const Voice &voice : m_voices) {
        if (voice.paused || !voice.data || voice.data->peakCount() == 0) {
            continue;
        }
        // A twentieth of a second: less than that trembles, more lags behind.
        const auto from = size_t(voice.positionMs * kSampleRate / 1000 / kPeakBlock);
        const size_t to = std::min(voice.data->peakCount(), from + 5);
        for (size_t i = from; i < to; ++i) {
            top = std::max(top, int(voice.data->peaks()[i].rms));
        }
    }
    return std::min(1.0, top / 32768.0 * 2.2);
}

// ---------------------------------------------------------------------------
// Volume
// ---------------------------------------------------------------------------

bool Player::boost() const { return m_settings->nuclearMode(); }

void Player::setBoost(bool on)
{
    if (on == boost()) {
        return;
    }
    m_settings->setNuclearMode(on);
    applyVolumes();
    // What is already playing switches over too: the button is pressed because
    // of what is being heard right now.
    for (const Voice &voice : std::as_const(m_voices)) {
        if (voice.kind == Kind::Sound || voice.kind == Kind::Private) {
            m_engine->setVoiceGain(voice.id, gainFor(voice.path));
        }
    }
    Q_EMIT changed();
}

void Player::setLoop(bool on)
{
    if (m_loop != on) {
        m_loop = on;
        Q_EMIT changed();
    }
}

void Player::applyVolumes()
{
    const float by = boost() ? kBoost : 1.0f;
    m_engine->setVolume(Output::Mic, m_settings->micVolume() * by);
    m_engine->setVolume(Output::Monitor,
                        m_settings->monitorEnabled() ? m_settings->monitorVolume() * by : 0.0f);
}

void Player::followGain(const QString &path)
{
    for (const Voice &voice : std::as_const(m_voices)) {
        if (voice.path == path && voice.kind != Kind::Catalog && voice.kind != Kind::Phrase) {
            m_engine->setVoiceGain(voice.id, gainFor(path));
        }
    }
}

void Player::setCatalogGain(float gain)
{
    for (const Voice &voice : std::as_const(m_voices)) {
        if (voice.kind == Kind::Catalog) {
            m_engine->setVoiceGain(voice.id, gain);
        }
    }
}

// ---------------------------------------------------------------------------
// Keeping count
// ---------------------------------------------------------------------------

void Player::followMoves(const QHash<QString, QString> &moved)
{
    for (Voice &voice : m_voices) {
        voice.path = moved.value(voice.path, voice.path);
    }
}

void Player::setWatched(bool watched)
{
    m_tick->setInterval(watched ? kWatchedMs : kUnwatchedMs);
}

bool Player::isAwake() const { return m_tick->isActive(); }

void Player::wake()
{
    if (!m_tick->isActive()) {
        m_tick->start();
    }
}

bool Player::hasEnded(const Voice &voice) const
{
    if (voice.started) {
        return true; // it had a position, and now it has none
    }
    // Not "it finished" but "it has not begun". We wait no longer than a
    // second: if the voice has still not appeared by then, it really did fail
    // to start.
    return QDateTime::currentMSecsSinceEpoch() - voice.startedAt >= kPickUpMs;
}

void Player::onTick()
{
    // Voices that have finished are freed here, on the interface thread: that
    // must not be done on the realtime one.
    m_engine->collectGarbage();

    QList<Voice> ended;
    bool anyMoving = false;
    for (qsizetype i = m_voices.size() - 1; i >= 0; --i) {
        Voice &voice = m_voices[i];
        const qint64 frame = m_engine->position(voice.id);
        if (frame >= 0) {
            voice.started = true;
            voice.positionMs = frame * 1000 / kSampleRate;
            anyMoving = anyMoving || !voice.paused;
        } else if (hasEnded(voice)) {
            ended.append(m_voices.takeAt(i));
        } else {
            anyMoving = true;
        }
    }

    for (const Voice &voice : std::as_const(ended)) {
        if (voice.data && voice.data->isFailed()) {
            // Not repeated even in a loop: it would fail again, sixty times a
            // second.
            Q_EMIT failed(tr("\"%1\" could not be read — the file is damaged or is not audio")
                              .arg(QFileInfo(voice.path).fileName()));
        } else if (m_loop && (voice.kind == Kind::Sound || voice.kind == Kind::Private)) {
            repeat(voice);
            anyMoving = true;
        }
    }

    if (!ended.isEmpty()) {
        Q_EMIT changed();
    }
    Q_EMIT moved();

    // A paused sound does not move, and there is nothing to be woken up for
    // until somebody touches it.
    if (!anyMoving && !m_engine->isPlaying()) {
        m_engine->collectGarbage();
        m_tick->stop();
    } else if (!anyMoving && !m_voices.isEmpty()) {
        m_tick->stop();
    }
}

} // namespace sp
