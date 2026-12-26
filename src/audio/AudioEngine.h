#pragma once

#include "audio/AudioData.h"
#include "audio/SpscQueue.h"

#include <pipewire/pipewire.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <string>

namespace sp {

/// Two independent outputs: one goes to the virtual microphone (which the
/// person on the other end hears), the other to your headphones. Their
/// volumes are separate.
enum class Output {
    Mic     = 0, ///< into pipecast_mic_sink → "Pipecast Microphone"
    Monitor = 1, ///< into the default output device
};
inline constexpr int kOutputCount = 2;

/// The maximum number of voices sounding at once per output. Hitting this
/// limit on a soundboard is all but impossible, and a fixed-size array
/// spares the realtime thread any allocations.
inline constexpr int kMaxVoices = 32;

/// The name of the virtual microphone's sink from config/99-pipecast.conf.
inline constexpr const char *kMicSinkName = "pipecast_mic_sink";

/// The playback engine on top of libpipewire.
///
/// How the threads talk to each other:
///
///   • the interface thread only puts commands into a queue and reads
///     atomics;
///   • the PipeWire realtime thread takes the commands, mixes, and
///     publishes playback positions;
///   • nothing is allocated or freed in the realtime thread — voices that
///     have finished travel back through a queue to be disposed of.
///
/// The two outputs are independent: if the monitor drops out (you switched
/// headphones), the microphone stream carries on as if nothing happened,
/// and the other way round.
class AudioEngine {
public:
    AudioEngine();
    ~AudioEngine();

    AudioEngine(const AudioEngine &) = delete;
    AudioEngine &operator=(const AudioEngine &) = delete;

    /// Brings PipeWire up and connects the streams.
    ///
    /// `connectMic` must be false when there is no virtual microphone in
    /// the system: otherwise PipeWire connects the microphone stream to
    /// the default speakers, and every sound is heard twice in the
    /// headphones.
    bool start(bool connectMic, std::string *error = nullptr);
    void stop();

    /// Connect or disconnect the virtual microphone output on the fly.
    /// Called when the microphone appears or disappears — there is no need
    /// to restart the application.
    void setMicOutputEnabled(bool enabled);
    bool micOutputEnabled() const { return m_micEnabled.load(std::memory_order_relaxed); }

    /// Starts a sound from the given frame. Returns a voice id that can
    /// later be used to stop it or seek. Zero if the engine is not
    /// running.
    /// Where to send the sound. "To me only" is there so you can check a
    /// sound without sending it to the other end.
    enum Destination { ToBoth, ToMonitorOnly };

    uint64_t play(const AudioDataPtr &data, int64_t startFrame = 0, float gain = 1.0f,
                  Destination destination = ToBoth);

    void stopVoice(uint64_t id);
    void stopAll();

    /// Changes the volume of a voice that is already sounding. It is what
    /// makes the sound's volume slider work during playback rather than
    /// only at the next start.
    void setVoiceGain(uint64_t id, float gain);

    void setPaused(uint64_t id, bool paused);
    void setPausedAll(bool paused);
    void seek(uint64_t id, int64_t frame);

    /// Output volumes, 0.0…2.0 (above unity is a boost for quiet files).
    void setVolume(Output out, float volume);
    float volume(Output out) const;

    /// The voice's current position in frames, or -1 if it has finished.
    int64_t position(uint64_t id) const;

    /// Whether anything at all is playing right now.
    bool isPlaying() const;

    /// Whether the stream is connected to its sink. If the microphone
    /// stream is not connected, Pipecast is playing into the void, and the
    /// interface says so.
    bool micStreamConnected() const { return m_streams[0].connected.load(std::memory_order_relaxed); }
    bool monitorStreamConnected() const { return m_streams[1].connected.load(std::memory_order_relaxed); }

    /// Lets go of the sounds whose voices have finished, and tells whether there
    /// were any. Call it from the interface thread: free() must not happen in the
    /// realtime thread.
    bool collectGarbage();

private:
    struct Command {
        enum Type : uint8_t {
            None = 0,
            Play,
            Stop,
            StopAll,
            SetPaused,
            SetPausedAll,
            Seek,
            SetGain,
        };

        Type         type  = None;
        uint64_t     id    = 0;
        int64_t      frame = 0;
        float        gain  = 1.0f;
        bool         flag  = false;
        AudioDataPtr data;
    };

    struct Voice {
        AudioDataPtr data;
        uint64_t id     = 0;
        int64_t  pos    = 0;
        float    gain   = 1.0f;
        /// Where the volume is heading. It differs from `gain` while a
        /// transition is under way: an instant jump of the multiplier in
        /// the middle of a wave is audible as a click, so the difference
        /// is spread across the samples inside the quantum.
        float    gainTarget = 1.0f;
        bool     active = false;
        bool     paused = false;
        /// A smooth fade on stopping. An abrupt cut gives a click that
        /// comes through a voice chat more clearly than the sound
        /// itself.
        bool     fadingOut = false;
        float    fade      = 1.0f;
    };

    /// Everything one output needs. Each output has its own voices and
    /// its own command queue, so the threads share nothing but the
    /// immutable buffers of audio.
    struct Stream {
        AudioEngine *engine = nullptr;
        Output       which  = Output::Mic;
        pw_stream   *stream = nullptr;
        spa_hook     listener{};

        std::array<Voice, kMaxVoices> voices{};
        SpscQueue<Command, 256>       commands;
        SpscQueue<AudioDataPtr, 512>  garbage;

        std::atomic<float> volume{1.0f};
        std::atomic<bool>  connected{false};
        std::atomic<int>   activeVoices{0};

        // Positions published outwards: slot → (id, position in frames).
        std::array<std::atomic<uint64_t>, kMaxVoices> pubId{};
        std::array<std::atomic<int64_t>,  kMaxVoices> pubPos{};
    };

    /// Creates the stream node but does not connect it to the graph yet.
    bool createStream(Stream &s, const char *nodeName, const char *description,
                      const char *targetObject, std::string *error);
    /// Connects a created stream. Call it with the loop locked.
    bool connectStreamLocked(Stream &s, std::string *error);

    void processStream(Stream &s);
    void drainCommands(Stream &s);
    void endVoice(Stream &s, int slot);
    void post(const Command &cmd, Destination destination = ToBoth);

    /// Whether anyone is processing this output. With the microphone
    /// switched off its stream has no realtime thread behind it: commands
    /// would pile up in the queue, and the positions would stay frozen.
    bool isServed(int output) const
    {
        return output != int(Output::Mic) || m_micEnabled.load(std::memory_order_relaxed);
    }

    static void onProcess(void *userdata);
    static void onStateChanged(void *userdata, enum pw_stream_state old,
                               enum pw_stream_state state, const char *error);

    pw_thread_loop *m_loop = nullptr;
    Stream          m_streams[kOutputCount];

    std::atomic<uint64_t> m_nextId{1};
    std::atomic<bool>     m_running{false};
    std::atomic<bool>     m_micEnabled{false};
};

} // namespace sp
