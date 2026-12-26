#include "playback/Player.h"

#include "audio/AudioEngine.h"
#include "audio/DecodeManager.h"
#include "core/Settings.h"
#include "core/SoundLibrary.h"

#include <QDateTime>
#include <QFileInfo>
#include <QTimer>

#include <algorithm>
#include <cmath>

namespace sp {
namespace {

/// Only the end of a sound matters here, and a repeat must not leave a hole one
/// can hear. Whoever draws it steps in between.
constexpr int kTickMs = 60;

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
    m_tick->setInterval(kTickMs);
    m_tick->setTimerType(Qt::PreciseTimer);
    connect(m_tick, &QTimer::timeout, this, &Player::step);
}

// ---------------------------------------------------------------------------
// Starting
// ---------------------------------------------------------------------------

float Player::gainFor(const QString &path) const
{
    // The overdrive multiplies it like everything else. It used to put every
    // sound at full first, so as to drive them all equally hard: four per cent
    // became six hundred, and one turned down to nothing was suddenly heard.
    const Sound *sound = m_library->find(path);
    return sound ? sound->gain() : 1.0f;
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
    voice.gain = gain;
    voice.startedAt = QDateTime::currentMSecsSinceEpoch();
    voice.positionMs = positionMs;
    voice.exactMs = qreal(positionMs);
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
        wake();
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
        wake();
        Q_EMIT changed();
    }
}

void Player::stopAll()
{
    m_engine->stopAll();
    if (!m_voices.isEmpty()) {
        m_voices.clear();
        wake(); // a paused one was not being followed, and has to be seen off too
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
            voice.exactMs = qreal(positionMs);
            voice.soughtAt = QDateTime::currentMSecsSinceEpoch();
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

bool Player::isAudible(const Voice &voice) const
{
    const bool toMe = m_settings->monitorEnabled() && m_settings->monitorVolume() > 0;
    const bool toThem = voice.isHeardByOthers() && m_settings->micVolume() > 0;
    return !voice.paused && voice.gain > 0 && (toMe || toThem);
}

qreal Player::levelNow() const
{
    int top = 0;
    for (const Voice &voice : m_voices) {
        if (!isAudible(voice) || !voice.data || voice.data->peakCount() == 0) {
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

void Player::lastPlayed(float *out, int count) const
{
    std::fill_n(out, count, 0.0f);
    for (const Voice &voice : m_voices) {
        if (!isAudible(voice) || !voice.data) {
            continue;
        }
        const int64_t from = voice.positionMs * kSampleRate / 1000 - count;
        const int64_t ready = voice.data->availableFrames(); // before the samples: they are there by then
        const int16_t *samples = voice.data->samples();
        for (int64_t i = std::max<int64_t>(0, -from); i < count && from + i < ready; ++i) {
            const int16_t *frame = samples + (from + i) * kChannels;
            out[i] += float(frame[0] + frame[1]) / 65536.0f;
        }
    }
    const float times = boost() ? kBoost : 1.0f;
    for (int i = 0; i < count; ++i) {
        out[i] = std::clamp(out[i] * times, -1.0f, 1.0f);
    }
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
    // What is already playing switches over too: the button is pressed because
    // of what is being heard right now.
    applyVolumes();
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
    // The same for both: one hears what the others hear, the overdrive included,
    // and nothing reaches them that one does not know about. Whoever wants it
    // otherwise sets the two volumes apart, by the link in the sidebar.
    const float by = boost() ? kBoost : 1.0f;
    m_engine->setVolume(Output::Mic, m_settings->micVolume() * by);
    m_engine->setVolume(Output::Monitor,
                        m_settings->monitorEnabled() ? m_settings->monitorVolume() * by : 0.0f);
}

void Player::followGain(const QString &path)
{
    for (Voice &voice : m_voices) {
        if (voice.path == path && voice.kind != Kind::Catalog && voice.kind != Kind::Phrase) {
            voice.gain = gainFor(path);
            m_engine->setVoiceGain(voice.id, voice.gain);
        }
    }
}

void Player::setCatalogGain(float gain)
{
    for (Voice &voice : m_voices) {
        if (voice.kind == Kind::Catalog) {
            voice.gain = gain;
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

bool Player::isAwake() const { return m_tick->isActive(); }

void Player::wake()
{
    if (!m_tick->isActive()) {
        m_tick->start();
        m_sinceStep.start();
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

/// The engine says where it is once for every portion of sound, some forty times
/// a second, and drawn like that a playhead hops. In between it goes on by the
/// clock, and is led gently towards what it is told.
void Player::follow(Voice &voice, qint64 frame, qreal passedMs) const
{
    constexpr qreal kFar = 150;    // no drift, but another place
    constexpr qreal kGently = 200;
    const qreal told = qreal(frame) * 1000 / kSampleRate;
    const qreal guess = voice.exactMs + (voice.paused ? 0 : passedMs);
    if (std::abs(told - guess) > kFar) {
        // Sent to another place, it goes on saying the old one until its next
        // portion.
        if (QDateTime::currentMSecsSinceEpoch() - voice.soughtAt > 120) {
            voice.exactMs = told;
        }
    } else {
        voice.exactMs = voice.paused || !voice.started ? told : guess + (told - guess) * std::min(1.0, passedMs / kGently);
    }
    voice.positionMs = qint64(voice.exactMs);
}

void Player::step()
{
    const qreal passed = m_sinceStep.isValid() ? qreal(m_sinceStep.nsecsElapsed()) / 1e6 : 0;
    m_sinceStep.start();
    // Voices that have finished are freed here, on the interface thread: that
    // must not be done on the realtime one.
    bool letGo = m_engine->collectGarbage();

    QList<Voice> ended;
    bool anyMoving = false;
    for (qsizetype i = m_voices.size() - 1; i >= 0; --i) {
        Voice &voice = m_voices[i];
        const qint64 frame = m_engine->position(voice.id);
        if (frame >= 0) {
            follow(voice, frame, passed);
            voice.started = true;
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
            Q_EMIT failed(tr("\"%1\" could not be read: the file is damaged or is not audio")
                              .arg(QFileInfo(voice.path).fileName()));
        } else if (m_loop && (voice.kind == Kind::Sound || voice.kind == Kind::Private)) {
            repeat(voice);
            anyMoving = true;
        }
    }

    if (!ended.isEmpty()) {
        ended.clear();
        letGo = true;
        Q_EMIT changed();
    }
    Q_EMIT moved();

    // A paused sound does not move, and there is nothing to be woken up for
    // until somebody touches it.
    if (!anyMoving && !m_engine->isPlaying()) {
        letGo = m_engine->collectGarbage() || letGo;
        m_tick->stop();
    } else if (!anyMoving && !m_voices.isEmpty()) {
        m_tick->stop();
    }
    if (letGo) {
        m_decoder->trim();
    }
}

} // namespace sp
