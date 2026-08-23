#include "audio/AudioEngine.h"

#include <spa/param/audio/format-utils.h>
#include <spa/pod/builder.h>
#include <spa/utils/result.h>

#include <algorithm>
#include <cstring>

namespace sp {
namespace {

/// Длина сглаживания при остановке — 8 мс. Достаточно, чтобы убрать
/// щелчок на обрыве, и слишком мало, чтобы это воспринималось как затухание.
constexpr float kFadeStep = 1.0f / (0.008f * kSampleRate);

/// Из s16 в float.
constexpr float kSampleScale = 1.0f / 32768.0f;

} // namespace

AudioEngine::AudioEngine()
{
    for (int i = 0; i < kOutputCount; ++i) {
        m_streams[i].engine = this;
        m_streams[i].which  = static_cast<Output>(i);
        for (int v = 0; v < kMaxVoices; ++v) {
            m_streams[i].pubId[v].store(0, std::memory_order_relaxed);
            m_streams[i].pubPos[v].store(0, std::memory_order_relaxed);
        }
    }
}

AudioEngine::~AudioEngine()
{
    stop();
}

// ---------------------------------------------------------------------------
// Запуск и остановка
// ---------------------------------------------------------------------------

bool AudioEngine::start(bool connectMic, std::string *error)
{
    if (m_running.load()) {
        return true;
    }

    pw_init(nullptr, nullptr);

    m_loop = pw_thread_loop_new("pipecast-audio", nullptr);
    if (!m_loop) {
        if (error) {
            *error = "не удалось создать поток PipeWire";
        }
        return false;
    }

    if (pw_thread_loop_start(m_loop) < 0) {
        if (error) {
            *error = "не удалось запустить поток PipeWire";
        }
        pw_thread_loop_destroy(m_loop);
        m_loop = nullptr;
        return false;
    }

    pw_thread_loop_lock(m_loop);

    // Микрофонный поток жёстко целится в sink виртуального микрофона.
    bool micOk = createStream(m_streams[0],
                              "pipecast-to-mic",
                              "Pipecast → микрофон",
                              kMicSinkName,
                              error);

    // Монитор идёт в устройство вывода по умолчанию — куда бы ты ни
    // переключил наушники, он поедет за ними.
    const bool monOk = createStream(m_streams[1],
                                    "pipecast-monitor",
                                    "Pipecast → наушники",
                                    nullptr,
                                    nullptr)
                    && connectStreamLocked(m_streams[1], nullptr);

    // Микрофонный поток подключаем, только если виртуальный микрофон
    // действительно существует. Иначе PipeWire, не найдя цели, честно
    // подключит его к колонкам по умолчанию — и каждый звук зазвучит
    // в наушниках дважды, а собеседник не услышит ничего.
    if (micOk && connectMic) {
        micOk = connectStreamLocked(m_streams[0], error);
        m_micEnabled.store(micOk, std::memory_order_relaxed);
    }

    pw_thread_loop_unlock(m_loop);

    if (!micOk && !monOk) {
        stop();
        return false;
    }

    m_running.store(true);
    return true;
}

void AudioEngine::setMicOutputEnabled(bool enabled)
{
    if (!m_loop || !m_streams[0].stream) {
        return;
    }
    if (m_micEnabled.load(std::memory_order_relaxed) == enabled) {
        return;
    }

    pw_thread_loop_lock(m_loop);
    if (enabled) {
        m_micEnabled.store(connectStreamLocked(m_streams[0], nullptr), std::memory_order_relaxed);
    } else {
        pw_stream_disconnect(m_streams[0].stream);
        m_streams[0].connected.store(false, std::memory_order_relaxed);
        m_micEnabled.store(false, std::memory_order_relaxed);
    }
    pw_thread_loop_unlock(m_loop);
}

bool AudioEngine::createStream(Stream &s, const char *nodeName, const char *description,
                               const char *targetObject, std::string *error)
{
    pw_properties *props = pw_properties_new(
        PW_KEY_MEDIA_TYPE,     "Audio",
        PW_KEY_MEDIA_CATEGORY, "Playback",
        PW_KEY_MEDIA_ROLE,     "Production",
        PW_KEY_APP_NAME,       "Pipecast",
        PW_KEY_APP_ID,         "io.github.pipecast",
        PW_KEY_NODE_NAME,        nodeName,
        PW_KEY_NODE_DESCRIPTION, description,
        // Небольшой квант: нажатие на звук должно отзываться сразу.
        PW_KEY_NODE_LATENCY,   "512/48000",
        nullptr);

    if (targetObject) {
        pw_properties_set(props, PW_KEY_TARGET_OBJECT, targetObject);
    }

    // Локальная статика, а не переменная файла: так колбэки могут
    // оставаться приватными деталями класса.
    static const pw_stream_events events = {
        .version       = PW_VERSION_STREAM_EVENTS,
        .state_changed = &AudioEngine::onStateChanged,
        .process       = &AudioEngine::onProcess,
    };

    s.stream = pw_stream_new_simple(pw_thread_loop_get_loop(m_loop),
                                    nodeName, props, &events, &s);
    if (!s.stream) {
        if (error) {
            *error = std::string("не удалось создать поток ") + nodeName;
        }
        return false;
    }

    return true;
}

bool AudioEngine::connectStreamLocked(Stream &s, std::string *error)
{
    uint8_t buffer[1024];
    spa_pod_builder b{};
    spa_pod_builder_init(&b, buffer, sizeof(buffer));

    spa_audio_info_raw info{};
    info.format      = SPA_AUDIO_FORMAT_F32;
    info.rate        = kSampleRate;
    info.channels    = kChannels;
    info.position[0] = SPA_AUDIO_CHANNEL_FL;
    info.position[1] = SPA_AUDIO_CHANNEL_FR;

    const spa_pod *params[1];
    params[0] = spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat, &info);

    const auto flags = static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT
                                                  | PW_STREAM_FLAG_MAP_BUFFERS
                                                  | PW_STREAM_FLAG_RT_PROCESS);

    const int rc = pw_stream_connect(s.stream, PW_DIRECTION_OUTPUT, PW_ID_ANY, flags, params, 1);
    if (rc < 0) {
        if (error) {
            *error = std::string("не удалось подключить поток: ") + spa_strerror(rc);
        }
        return false;
    }

    return true;
}

void AudioEngine::stop()
{
    if (m_loop) {
        pw_thread_loop_lock(m_loop);
        for (auto &s : m_streams) {
            if (s.stream) {
                pw_stream_destroy(s.stream);
                s.stream = nullptr;
            }
        }
        pw_thread_loop_unlock(m_loop);

        pw_thread_loop_stop(m_loop);
        pw_thread_loop_destroy(m_loop);
        m_loop = nullptr;
    }

    m_running.store(false);

    // Потоков больше нет — можно спокойно разобрать всё, что осталось.
    for (auto &s : m_streams) {
        for (auto &v : s.voices) {
            v.data.reset();
            v.active = false;
        }
        s.connected.store(false);
        s.activeVoices.store(0);
    }
    collectGarbage();
}

// ---------------------------------------------------------------------------
// Команды из потока интерфейса
// ---------------------------------------------------------------------------

void AudioEngine::post(const Command &cmd, Destination destination)
{
    // Команда уходит в оба выхода: у каждого свой экземпляр голоса,
    // общие у них только неизменяемые семплы.
    //
    // Для прослушивания «только себе» микрофонный выход пропускается —
    // собеседник в этот момент не слышит ничего.
    for (int i = 0; i < kOutputCount; ++i) {
        if (destination == ToMonitorOnly && i == int(Output::Mic)) {
            continue;
        }
        m_streams[i].commands.push(cmd);
    }
}

uint64_t AudioEngine::play(const AudioDataPtr &data, int64_t startFrame, float gain,
                           Destination destination)
{
    if (!m_running.load() || !data) {
        return 0;
    }

    Command cmd;
    cmd.type  = Command::Play;
    cmd.id    = m_nextId.fetch_add(1, std::memory_order_relaxed);
    cmd.frame = std::max<int64_t>(0, startFrame);
    cmd.gain  = gain;
    cmd.data  = data;

    post(cmd, destination);
    return cmd.id;
}

void AudioEngine::stopVoice(uint64_t id)
{
    Command cmd;
    cmd.type = Command::Stop;
    cmd.id   = id;
    post(cmd);
}

void AudioEngine::stopAll()
{
    Command cmd;
    cmd.type = Command::StopAll;
    post(cmd);
}

void AudioEngine::setVoiceGain(uint64_t id, float gain)
{
    Command cmd;
    cmd.type = Command::SetGain;
    cmd.id   = id;
    cmd.gain = gain;
    post(cmd);
}

void AudioEngine::setPaused(uint64_t id, bool paused)
{
    Command cmd;
    cmd.type = Command::SetPaused;
    cmd.id   = id;
    cmd.flag = paused;
    post(cmd);
}

void AudioEngine::setPausedAll(bool paused)
{
    Command cmd;
    cmd.type = Command::SetPausedAll;
    cmd.flag = paused;
    post(cmd);
}

void AudioEngine::seek(uint64_t id, int64_t frame)
{
    Command cmd;
    cmd.type  = Command::Seek;
    cmd.id    = id;
    cmd.frame = std::max<int64_t>(0, frame);
    post(cmd);
}

void AudioEngine::setVolume(Output out, float volume)
{
    // Потолок высоко поднят ради режима недопустимой громкости: всё, что
    // вылезет за единицу, срежется ограничителем в микшере и превратится
    // в грязный перегруз — ровно то, чего от этого режима и ждут.
    m_streams[static_cast<int>(out)].volume.store(std::clamp(volume, 0.0f, 16.0f),
                                                 std::memory_order_relaxed);
}

float AudioEngine::volume(Output out) const
{
    return m_streams[static_cast<int>(out)].volume.load(std::memory_order_relaxed);
}

int64_t AudioEngine::position(uint64_t id) const
{
    // Позицию публикуют оба выхода; берём первый, который знает про голос.
    for (const auto &s : m_streams) {
        for (int v = 0; v < kMaxVoices; ++v) {
            if (s.pubId[v].load(std::memory_order_acquire) == id) {
                return s.pubPos[v].load(std::memory_order_relaxed);
            }
        }
    }
    return -1;
}

bool AudioEngine::isPlaying() const
{
    for (const auto &s : m_streams) {
        if (s.activeVoices.load(std::memory_order_relaxed) > 0) {
            return true;
        }
    }
    return false;
}

void AudioEngine::collectGarbage()
{
    AudioDataPtr dead;
    for (auto &s : m_streams) {
        while (s.garbage.pop(dead)) {
            dead.reset(); // освобождение случается здесь, а не в realtime-потоке
        }
    }
}

// ---------------------------------------------------------------------------
// Realtime-поток
// ---------------------------------------------------------------------------

void AudioEngine::endVoice(Stream &s, int slot)
{
    Voice &v = s.voices[slot];

    // Не уничтожаем shared_ptr здесь — только переносим. Уничтожение
    // может дёрнуть free() на сотни мегабайт, и это последнее, что стоит
    // делать в потоке, у которого есть дедлайн в пару миллисекунд.
    if (!s.garbage.push(std::move(v.data))) {
        // Очередь утилизации переполнена (интерфейс завис?). Отпускаем
        // здесь — заикание лучше, чем утечка.
        v.data.reset();
    }

    v.active    = false;
    v.paused    = false;
    v.fadingOut = false;
    v.fade      = 1.0f;
    v.pos       = 0;
    v.id        = 0;

    s.pubId[slot].store(0, std::memory_order_release);
}

void AudioEngine::drainCommands(Stream &s)
{
    Command c;
    while (s.commands.pop(c)) {
        switch (c.type) {
        case Command::Play: {
            int slot = -1;
            for (int i = 0; i < kMaxVoices; ++i) {
                if (!s.voices[i].active) {
                    slot = i;
                    break;
                }
            }

            if (slot < 0) {
                // Все голоса заняты — новый звук просто не берём,
                // но данные всё равно отдаём на утилизацию как положено.
                if (!s.garbage.push(std::move(c.data))) {
                    c.data.reset();
                }
                break;
            }

            Voice &v    = s.voices[slot];
            v.data      = std::move(c.data);
            v.id        = c.id;
            v.pos       = c.frame;
            v.gain      = c.gain;
            v.gainTarget = c.gain;
            v.active    = true;
            v.paused    = false;
            v.fadingOut = false;
            v.fade      = 1.0f;

            s.pubPos[slot].store(v.pos, std::memory_order_relaxed);
            s.pubId[slot].store(v.id, std::memory_order_release);
            break;
        }

        case Command::Stop:
            for (auto &v : s.voices) {
                if (v.active && v.id == c.id) {
                    v.fadingOut = true;
                    v.paused    = false;
                }
            }
            break;

        case Command::StopAll:
            for (auto &v : s.voices) {
                if (v.active) {
                    v.fadingOut = true;
                    v.paused    = false;
                }
            }
            break;

        case Command::SetPaused:
            for (auto &v : s.voices) {
                if (v.active && v.id == c.id) {
                    v.paused = c.flag;
                }
            }
            break;

        case Command::SetPausedAll:
            for (auto &v : s.voices) {
                if (v.active) {
                    v.paused = c.flag;
                }
            }
            break;

        case Command::Seek:
            for (auto &v : s.voices) {
                if (v.active && v.id == c.id) {
                    v.pos = c.frame;
                }
            }
            break;

        case Command::SetGain:
            for (auto &v : s.voices) {
                if (v.active && v.id == c.id) {
                    v.gainTarget = c.gain;
                }
            }
            break;

        case Command::None:
            break;
        }
    }
}

void AudioEngine::processStream(Stream &s)
{
    pw_buffer *pwb = pw_stream_dequeue_buffer(s.stream);
    if (!pwb) {
        return;
    }

    spa_buffer *buf = pwb->buffer;
    auto *out = static_cast<float *>(buf->datas[0].data);
    if (!out) {
        pw_stream_queue_buffer(s.stream, pwb);
        return;
    }

    const uint32_t stride    = sizeof(float) * kChannels;
    const uint32_t maxFrames = buf->datas[0].maxsize / stride;

    uint32_t frames = maxFrames;
    if (pwb->requested > 0) {
        frames = std::min<uint32_t>(static_cast<uint32_t>(pwb->requested), maxFrames);
    }

    drainCommands(s);

    std::memset(out, 0, static_cast<size_t>(frames) * stride);

    const float master = s.volume.load(std::memory_order_relaxed);
    int active = 0;

    for (int slot = 0; slot < kMaxVoices; ++slot) {
        Voice &v = s.voices[slot];
        if (!v.active) {
            continue;
        }

        ++active;

        if (v.paused) {
            s.pubPos[slot].store(v.pos, std::memory_order_relaxed);
            continue;
        }

        const AudioData *d = v.data.get();

        // Порядок важен: сначала флаг завершения, потом граница. Если
        // декодер уже закончил, прочитанная следом граница точно финальная,
        // и мы не оборвём звук на середине недокодированного файла.
        const bool    complete = d->isComplete();
        const int64_t avail    = d->availableFrames();
        const int16_t *src     = d->samples();

        const float scale = master * kSampleScale;

        // Если громкость этого голоса поменяли на лету, разбираем разницу
        // по семплам за один квант. Скачок множителя на границе кванта
        // слышен ровно тем же щелчком, ради которого сделано затухание.
        const float gainStep = frames > 0 ? (v.gainTarget - v.gain) / float(frames) : 0.0f;

        uint32_t i = 0;
        for (; i < frames; ++i) {
            if (v.pos >= avail) {
                break;
            }

            v.gain += gainStep;
            const float g = v.gain * scale * v.fade;
            out[i * kChannels]     += static_cast<float>(src[v.pos * kChannels]) * g;
            out[i * kChannels + 1] += static_cast<float>(src[v.pos * kChannels + 1]) * g;
            ++v.pos;

            if (v.fadingOut) {
                v.fade -= kFadeStep;
                if (v.fade <= 0.0f) {
                    v.fade = 0.0f;
                    break;
                }
            }
        }

        s.pubPos[slot].store(v.pos, std::memory_order_relaxed);

        const bool faded = v.fadingOut && v.fade <= 0.0f;
        const bool ended = complete && v.pos >= avail;

        if (faded || ended) {
            endVoice(s, slot);
            --active;
        }
        // Если данные ещё не докодировались (v.pos >= avail, но !complete),
        // голос остаётся жив и в этом кванте просто молчит. На практике
        // декодер обгоняет воспроизведение в десятки раз, так что это
        // случается разве что на первых миллисекундах огромного файла.
    }

    s.activeVoices.store(active, std::memory_order_relaxed);

    // Мягкое ограничение: несколько одновременных звуков на полной
    // громкости легко вылезают за пределы, а клиппинг в микрофоне
    // собеседник слышит как хрип.
    const uint32_t samples = frames * kChannels;
    for (uint32_t i = 0; i < samples; ++i) {
        out[i] = std::clamp(out[i], -1.0f, 1.0f);
    }

    buf->datas[0].chunk->offset = 0;
    buf->datas[0].chunk->stride = static_cast<int32_t>(stride);
    buf->datas[0].chunk->size   = frames * stride;

    pw_stream_queue_buffer(s.stream, pwb);
}

void AudioEngine::onProcess(void *userdata)
{
    auto *s = static_cast<Stream *>(userdata);
    s->engine->processStream(*s);
}

void AudioEngine::onStateChanged(void *userdata, enum pw_stream_state /*old*/,
                                 enum pw_stream_state state, const char * /*error*/)
{
    auto *s = static_cast<Stream *>(userdata);
    s->connected.store(state == PW_STREAM_STATE_STREAMING || state == PW_STREAM_STATE_PAUSED,
                       std::memory_order_relaxed);
}

} // namespace sp
