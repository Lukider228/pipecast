#pragma once

#include "audio/AudioData.h"
#include "audio/SpscQueue.h"

#include <pipewire/pipewire.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <string>

namespace sp {

/// Два независимых выхода: один уходит в виртуальный микрофон (его слышит
/// собеседник), второй — в твои наушники. Громкости у них раздельные.
enum class Output {
    Mic     = 0, ///< в pipecast_mic_sink → «Pipecast Microphone»
    Monitor = 1, ///< в устройство вывода по умолчанию
};
inline constexpr int kOutputCount = 2;

/// Максимум одновременно звучащих голосов на выход. Упереться в этот
/// предел на саундпаде практически нельзя, а фиксированный размер массива
/// избавляет realtime-поток от аллокаций.
inline constexpr int kMaxVoices = 32;

/// Имя sink-а виртуального микрофона из config/99-pipecast.conf.
inline constexpr const char *kMicSinkName = "pipecast_mic_sink";

/// Движок воспроизведения поверх libpipewire.
///
/// Устройство разговора между потоками:
///
///   • поток интерфейса только кладёт команды в очередь и читает атомики;
///   • realtime-поток PipeWire забирает команды, микширует и публикует
///     позиции воспроизведения;
///   • ничего не выделяется и не освобождается в realtime-потоке —
///     отыгравшие голоса уезжают обратно в очередь на утилизацию.
///
/// Оба выхода независимы: если монитор отвалился (переключил наушники),
/// микрофонный поток продолжает играть как ни в чём не бывало, и наоборот.
class AudioEngine {
public:
    AudioEngine();
    ~AudioEngine();

    AudioEngine(const AudioEngine &) = delete;
    AudioEngine &operator=(const AudioEngine &) = delete;

    /// Поднимает PipeWire и подключает потоки.
    ///
    /// `connectMic` должен быть false, если виртуального микрофона в системе
    /// нет: иначе PipeWire подключит микрофонный поток к колонкам по
    /// умолчанию, и каждый звук будет слышен в наушниках дважды.
    bool start(bool connectMic, std::string *error = nullptr);
    void stop();

    /// Подключить или отключить выход в виртуальный микрофон на лету.
    /// Вызывается, когда микрофон появился или пропал — приложение
    /// перезапускать не нужно.
    void setMicOutputEnabled(bool enabled);
    bool micOutputEnabled() const { return m_micEnabled.load(std::memory_order_relaxed); }

    /// Запускает звук с указанного кадра. Возвращает id голоса, по которому
    /// потом можно остановить или перемотать. Ноль — если движок не запущен.
    /// Куда отправлять звук. Прослушивание «только себе» нужно, чтобы
    /// проверить звук, не отправляя его собеседнику.
    enum Destination { ToBoth, ToMonitorOnly };

    uint64_t play(const AudioDataPtr &data, int64_t startFrame = 0, float gain = 1.0f,
                  Destination destination = ToBoth);

    void stopVoice(uint64_t id);
    void stopAll();

    /// Меняет громкость голоса, который уже звучит. Нужно, чтобы ползунок
    /// громкости звука работал прямо во время прослушивания, а не только
    /// при следующем запуске.
    void setVoiceGain(uint64_t id, float gain);

    void setPaused(uint64_t id, bool paused);
    void setPausedAll(bool paused);
    void seek(uint64_t id, int64_t frame);

    /// Громкости выходов, 0.0…2.0 (выше единицы — усиление тихих файлов).
    void setVolume(Output out, float volume);
    float volume(Output out) const;

    /// Текущая позиция голоса в кадрах, или -1 если он уже отыграл.
    int64_t position(uint64_t id) const;

    /// Есть ли хоть что-то играющее прямо сейчас.
    bool isPlaying() const;

    /// Подключён ли поток к своему приёмнику. Если микрофонный поток не
    /// подключён — Pipecast играет «в никуда», интерфейс это показывает.
    bool micStreamConnected() const { return m_streams[0].connected.load(std::memory_order_relaxed); }
    bool monitorStreamConnected() const { return m_streams[1].connected.load(std::memory_order_relaxed); }

    /// Освобождает память отыгравших голосов. Вызывать из потока интерфейса
    /// по таймеру: free() не должен случаться в realtime-потоке.
    void collectGarbage();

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
        /// Куда громкость едет. Отличается от `gain`, пока идёт переход:
        /// мгновенный скачок множителя посреди волны слышен щелчком, поэтому
        /// разницу разбираем по семплам внутри кванта.
        float    gainTarget = 1.0f;
        bool     active = false;
        bool     paused = false;
        /// Плавное затухание при остановке. Резкий обрыв даёт щелчок,
        /// который в голосовом чате слышно отчётливее самого звука.
        bool     fadingOut = false;
        float    fade      = 1.0f;
    };

    /// Всё, что нужно одному выходу. У каждого выхода свои голоса и своя
    /// очередь команд, поэтому потоки не делят между собой ничего, кроме
    /// неизменяемых буферов со звуком.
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

        // Публикуемые наружу позиции: слот → (id, позиция в кадрах).
        std::array<std::atomic<uint64_t>, kMaxVoices> pubId{};
        std::array<std::atomic<int64_t>,  kMaxVoices> pubPos{};
    };

    /// Создаёт узел потока, но ещё не подключает его к графу.
    bool createStream(Stream &s, const char *nodeName, const char *description,
                      const char *targetObject, std::string *error);
    /// Подключает созданный поток. Вызывать с захваченным loop-ом.
    bool connectStreamLocked(Stream &s, std::string *error);

    void processStream(Stream &s);
    void drainCommands(Stream &s);
    void endVoice(Stream &s, int slot);
    void post(const Command &cmd, Destination destination = ToBoth);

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
