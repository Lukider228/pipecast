#include "audio/BroadcastMixer.h"

#include <pipewire/pipewire.h>
#include <pipewire/filter.h>

#include <QCoreApplication>

#include <algorithm>
#include <cmath>

namespace sp {
namespace {

constexpr const char *kNodeName = "pipecast_broadcast";

/// The port names are visible in patchbays such as qpwgraph and Helvum.
/// Whoever opens one should be able to tell what is what without
/// guessing.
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
                        "Could not create the mixer stream.");
        }
        return false;
    }

    // media.class is deliberately NOT set. Write Audio/Sink here and the
    // node turns back into a device that pushes into the headphone
    // chooser — the very thing this was all started to get away from.
    m_filter = pw_filter_new_simple(
        pw_thread_loop_get_loop(m_loop), kNodeName,
        pw_properties_new(
            PW_KEY_MEDIA_TYPE,     "Audio",
            PW_KEY_MEDIA_CATEGORY, "Filter",
            PW_KEY_MEDIA_ROLE,     "DSP",
            PW_KEY_NODE_NAME,      kNodeName,
            PW_KEY_NODE_DESCRIPTION, "Pipecast Broadcast",
            // The node lives exactly as long as our connection: if
            // Pipecast crashes, the broadcast will not be left hanging
            // about on its own.
            PW_KEY_OBJECT_LINGER,  "false",
            nullptr),
        &kFilterEvents, this);

    if (!m_filter) {
        stop();
        if (error) {
            *error = QCoreApplication::translate("BroadcastMixer",
                        "Could not create the broadcast node.");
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
                        "Could not connect the broadcast node to PipeWire.");
        }
        return false;
    }

    if (pw_thread_loop_start(m_loop) < 0) {
        stop();
        if (error) {
            *error = QCoreApplication::translate("BroadcastMixer",
                        "Could not start the mixer stream.");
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
    for (auto &sample : m_heard) {
        sample.store(0.0f, std::memory_order_relaxed);
    }
}

void BroadcastMixer::lastHeard(float *out, int count) const
{
    const uint32_t end = m_heardAt.load(std::memory_order_acquire);
    for (int i = 0; i < count; ++i) {
        out[i] = m_heard[(end - uint32_t(count) + uint32_t(i)) & (kHeard - 1)].load(std::memory_order_relaxed);
    }
}

void BroadcastMixer::setLevel(int percent, float times)
{
    m_gain.store(std::clamp(percent, 0, 150) / 100.0f * times, std::memory_order_relaxed);
}

float BroadcastMixer::takePeak()
{
    // Take it and clear it: otherwise the meter would freeze at the last
    // spike and never come down.
    return m_peak.exchange(0.0f, std::memory_order_relaxed);
}

void BroadcastMixer::onProcess(void *data, ::spa_io_position *position)
{
    auto *self = static_cast<BroadcastMixer *>(data);
    const uint32_t frames = position->clock.duration;

    const float gain = self->m_gain.load(std::memory_order_relaxed);
    float peak = 0.0f;
    const bool observed = self->m_observed.load(std::memory_order_relaxed);
    const uint32_t at = self->m_heardAt.load(std::memory_order_relaxed);
    // Half of each channel: the left one is put down, the right one added to it.
    const auto note = [self, at](int channel, uint32_t i, float sample) {
        auto &place = self->m_heard[(at + i) & (kHeard - 1)];
        place.store((channel ? place.load(std::memory_order_relaxed) : 0.0f) + sample * 0.5f,
                    std::memory_order_relaxed);
    };

    for (int channel = 0; channel < 2; ++channel) {
        auto *in  = static_cast<float *>(
            pw_filter_get_dsp_buffer(self->m_in[channel], frames));
        auto *out = static_cast<float *>(
            pw_filter_get_dsp_buffer(self->m_out[channel], frames));

        if (!out) {
            continue;
        }

        // There may be nothing connected to the input — then there is no
        // buffer, and the output has to be honestly zeroed rather than
        // left holding the previous audio.
        if (!in) {
            std::fill_n(out, frames, 0.0f);
            for (uint32_t i = 0; observed && i < frames; ++i) {
                note(channel, i, 0.0f);
            }
            continue;
        }

        for (uint32_t i = 0; i < frames; ++i) {
            const float sample = std::clamp(in[i] * gain, -1.0f, 1.0f);
            out[i] = sample;
            peak = std::max(peak, std::fabs(sample));
            if (observed) {
                note(channel, i, sample);
            }
        }
    }
    self->m_heardAt.store(at + frames, std::memory_order_release);

    // We publish the maximum rather than the last value: dozens of quanta
    // pass between two glances from the interface, and a spike must not be
    // lost.
    float previous = self->m_peak.load(std::memory_order_relaxed);
    while (peak > previous
           && !self->m_peak.compare_exchange_weak(previous, peak,
                                                  std::memory_order_relaxed)) {
    }
}

} // namespace sp
