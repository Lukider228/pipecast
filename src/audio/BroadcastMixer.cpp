#include "audio/BroadcastMixer.h"

#include <pipewire/pipewire.h>
#include <pipewire/filter.h>

#include <QCoreApplication>

#include <algorithm>
#include <cmath>

namespace sp {
namespace {

constexpr const char *kNodeName = "pipecast_broadcast";

/// Имена портов видны в патчбеях вроде qpwgraph и Helvum. Пусть человек,
/// открывший их, понимает, что где, без гадания.
constexpr const char *kInNames[2]  = {"broadcast_in_FL",  "broadcast_in_FR"};
constexpr const char *kOutNames[2] = {"broadcast_out_FL", "broadcast_out_FR"};

const pw_filter_events kFilterEvents = {
    .version = PW_VERSION_FILTER_EVENTS,
    .process = &BroadcastMixer::onProcess,
};

} // namespace

const char *BroadcastMixer::nodeName()
{
    return kNodeName;
}

BroadcastMixer::BroadcastMixer() = default;

BroadcastMixer::~BroadcastMixer()
{
    stop();
}

bool BroadcastMixer::start(QString *error)
{
    if (m_filter) {
        return true;
    }

    pw_init(nullptr, nullptr);

    m_loop = pw_thread_loop_new("pipecast-mixer", nullptr);
    if (!m_loop) {
        if (error) {
            *error = QCoreApplication::translate("BroadcastMixer",
                        "Не удалось создать поток смесителя.");
        }
        return false;
    }

    // media.class намеренно НЕ задаём. Стоит написать сюда Audio/Sink —
    // и узел снова станет устройством, вылезающим в выборе наушников,
    // ради ухода от которого всё и затевалось.
    m_filter = pw_filter_new_simple(
        pw_thread_loop_get_loop(m_loop), kNodeName,
        pw_properties_new(
            PW_KEY_MEDIA_TYPE,     "Audio",
            PW_KEY_MEDIA_CATEGORY, "Filter",
            PW_KEY_MEDIA_ROLE,     "DSP",
            PW_KEY_NODE_NAME,      kNodeName,
            PW_KEY_NODE_DESCRIPTION, "Pipecast Broadcast",
            // Узел живёт ровно столько, сколько наше подключение: если
            // Pipecast упадёт, эфир не останется висеть сам по себе.
            PW_KEY_OBJECT_LINGER,  "false",
            nullptr),
        &kFilterEvents, this);

    if (!m_filter) {
        stop();
        if (error) {
            *error = QCoreApplication::translate("BroadcastMixer",
                        "Не удалось создать узел эфира.");
        }
        return false;
    }

    for (int channel = 0; channel < 2; ++channel) {
        m_in[channel] = pw_filter_add_port(
            m_filter, PW_DIRECTION_INPUT, PW_FILTER_PORT_FLAG_MAP_BUFFERS, 0,
            pw_properties_new(PW_KEY_FORMAT_DSP, "32 bit float mono audio",
                              PW_KEY_PORT_NAME,  kInNames[channel],
                              nullptr),
            nullptr, 0);

        m_out[channel] = pw_filter_add_port(
            m_filter, PW_DIRECTION_OUTPUT, PW_FILTER_PORT_FLAG_MAP_BUFFERS, 0,
            pw_properties_new(PW_KEY_FORMAT_DSP, "32 bit float mono audio",
                              PW_KEY_PORT_NAME,  kOutNames[channel],
                              nullptr),
            nullptr, 0);
    }

    if (pw_filter_connect(m_filter, PW_FILTER_FLAG_RT_PROCESS, nullptr, 0) < 0) {
        stop();
        if (error) {
            *error = QCoreApplication::translate("BroadcastMixer",
                        "Не удалось подключить узел эфира к PipeWire.");
        }
        return false;
    }

    if (pw_thread_loop_start(m_loop) < 0) {
        stop();
        if (error) {
            *error = QCoreApplication::translate("BroadcastMixer",
                        "Не удалось запустить поток смесителя.");
        }
        return false;
    }

    return true;
}

void BroadcastMixer::stop()
{
    if (m_loop) {
        pw_thread_loop_stop(m_loop);
    }
    if (m_filter) {
        pw_filter_destroy(m_filter);
        m_filter = nullptr;
    }
    if (m_loop) {
        pw_thread_loop_destroy(m_loop);
        m_loop = nullptr;
    }

    m_in[0] = m_in[1] = nullptr;
    m_out[0] = m_out[1] = nullptr;
    m_peak.store(0.0f, std::memory_order_relaxed);
}

void BroadcastMixer::setLevel(int percent)
{
    m_gain.store(std::clamp(percent, 0, 150) / 100.0f, std::memory_order_relaxed);
}

float BroadcastMixer::takePeak()
{
    // Забираем и обнуляем: иначе показометр застывал бы на последнем
    // всплеске и никогда не опускался.
    return m_peak.exchange(0.0f, std::memory_order_relaxed);
}

void BroadcastMixer::onProcess(void *data, ::spa_io_position *position)
{
    auto *self = static_cast<BroadcastMixer *>(data);
    const uint32_t frames = position->clock.duration;

    const float gain = self->m_gain.load(std::memory_order_relaxed);
    float peak = 0.0f;

    for (int channel = 0; channel < 2; ++channel) {
        auto *in  = static_cast<float *>(
            pw_filter_get_dsp_buffer(self->m_in[channel], frames));
        auto *out = static_cast<float *>(
            pw_filter_get_dsp_buffer(self->m_out[channel], frames));

        if (!out) {
            continue;
        }

        // Ко входу может быть никто не подключён — тогда буфера нет, и
        // выход надо честно занулить, а не оставить в нём прошлый звук.
        if (!in) {
            std::fill_n(out, frames, 0.0f);
            continue;
        }

        for (uint32_t i = 0; i < frames; ++i) {
            const float sample = in[i] * gain;
            out[i] = sample;
            peak = std::max(peak, std::fabs(sample));
        }
    }

    // Публикуем максимум, а не последнее значение: между двумя взглядами
    // интерфейса проходят десятки квантов, и всплеск не должен потеряться.
    float previous = self->m_peak.load(std::memory_order_relaxed);
    while (peak > previous
           && !self->m_peak.compare_exchange_weak(previous, peak,
                                                  std::memory_order_relaxed)) {
    }
}

} // namespace sp
