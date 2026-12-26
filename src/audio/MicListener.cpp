#include "audio/MicListener.h"

#include "audio/AudioData.h"

#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>

namespace sp {
namespace {

const pw_stream_events kEvents = {
    .version = PW_VERSION_STREAM_EVENTS,
    .process = &MicListener::onProcess,
};

} // namespace

MicListener::~MicListener() { stop(); }

bool MicListener::start()
{
    if (m_stream) {
        return true;
    }
    pw_init(nullptr, nullptr);
    m_loop = pw_thread_loop_new("pipecast-lamps", nullptr);
    if (!m_loop) {
        return false;
    }
    m_stream = pw_stream_new_simple(
        pw_thread_loop_get_loop(m_loop), "pipecast-lamps",
        pw_properties_new(
            PW_KEY_MEDIA_TYPE,       "Audio",
            PW_KEY_MEDIA_CATEGORY,   "Capture",
            PW_KEY_NODE_NAME,        "pipecast_lamps",
            PW_KEY_NODE_DESCRIPTION, "Pipecast: the lamps",
            // Somebody who only looks, and for whose sake nothing is to be hurried.
            PW_KEY_STREAM_MONITOR,   "true",
            // To this one and no other. Without it PipeWire would give us the
            // ordinary microphone, and the lamps would lie.
            PW_KEY_TARGET_OBJECT,    "pipecast_mic",
            PW_KEY_NODE_DONT_RECONNECT, "true",
            nullptr),
        &kEvents, this);

    uint8_t room[1024];
    spa_pod_builder builder = SPA_POD_BUILDER_INIT(room, sizeof(room));
    spa_audio_info_raw info = {};
    info.format = SPA_AUDIO_FORMAT_F32;
    info.rate = kSampleRate;
    info.channels = kChannels;
    info.position[0] = SPA_AUDIO_CHANNEL_FL;
    info.position[1] = SPA_AUDIO_CHANNEL_FR;
    const spa_pod *params[] = {spa_format_audio_raw_build(&builder, SPA_PARAM_EnumFormat, &info)};

    const auto flags = pw_stream_flags(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS
                                       | PW_STREAM_FLAG_RT_PROCESS);
    if (!m_stream || pw_stream_connect(m_stream, PW_DIRECTION_INPUT, PW_ID_ANY, flags, params, 1) < 0
        || pw_thread_loop_start(m_loop) < 0) {
        stop();
        return false;
    }
    return true;
}

void MicListener::stop()
{
    if (m_loop) {
        pw_thread_loop_stop(m_loop);
    }
    if (m_stream) {
        pw_stream_destroy(m_stream);
        m_stream = nullptr;
    }
    if (m_loop) {
        pw_thread_loop_destroy(m_loop);
        m_loop = nullptr;
    }
    for (auto &sample : m_heard) {
        sample.store(0.0f, std::memory_order_relaxed);
    }
}

void MicListener::lastHeard(float *out, int count) const
{
    const uint32_t end = m_at.load(std::memory_order_acquire);
    for (int i = 0; i < count; ++i) {
        out[i] = m_heard[(end - uint32_t(count) + uint32_t(i)) & (kKept - 1)].load(std::memory_order_relaxed);
    }
}

void MicListener::onProcess(void *data)
{
    auto *self = static_cast<MicListener *>(data);
    pw_buffer *got = pw_stream_dequeue_buffer(self->m_stream);
    if (!got) {
        return;
    }
    const spa_data &part = got->buffer->datas[0];
    if (part.data && part.chunk) {
        const uint32_t frames = part.chunk->size / (sizeof(float) * uint32_t(kChannels));
        const auto *samples = reinterpret_cast<const float *>(static_cast<const uint8_t *>(part.data) + part.chunk->offset);
        const uint32_t at = self->m_at.load(std::memory_order_relaxed);
        for (uint32_t i = 0; i < frames; ++i) {
            self->m_heard[(at + i) & (kKept - 1)].store((samples[i * 2] + samples[i * 2 + 1]) * 0.5f,
                                                        std::memory_order_relaxed);
        }
        self->m_at.store(at + frames, std::memory_order_release);
    }
    pw_stream_queue_buffer(self->m_stream, got);
}

} // namespace sp
