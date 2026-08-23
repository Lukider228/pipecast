#pragma once

#include <QString>

#include <atomic>

struct pw_thread_loop;
struct pw_filter;
/// В глобальном пространстве, а не внутри namespace sp: иначе компилятор
/// заводит отдельный тип sp::spa_io_position, и обратный вызов PipeWire
/// перестаёт подходить по сигнатуре.
struct spa_io_position;

namespace sp {

/// Смеситель эфира: узел, в который стекается звук выбранных приложений
/// и уходит дальше в виртуальный микрофон.
///
/// Раньше на этом месте был системный приёмник, созданный через
/// `pactl load-module module-null-sink`. Он работал, но был НАСТОЯЩИМ
/// звуковым устройством — и потому лез в список наушников рядом с
/// колонками и гарнитурой. Спрятать его нельзя: в PulseAudio, через
/// который рабочий стол показывает устройства, понятия «скрытый
/// приёмник» не существует, проверено на всех подходящих свойствах.
///
/// Здесь узел не устройство, а фильтр. У него есть входы и выходы, но
/// нет `media.class = Audio/Sink`, поэтому в выборе наушников он не
/// появляется вовсе. Приложение не должно оставлять следов в чужих
/// списках.
///
/// Заодно исчезли: загрузка и выгрузка модуля через `pactl`, отдельный
/// процесс `parec` для индикатора уровня и управление громкостью через
/// внешнюю команду. Уровень теперь считается там же, где звук проходит.
class BroadcastMixer {
public:
    BroadcastMixer();
    ~BroadcastMixer();

    BroadcastMixer(const BroadcastMixer &) = delete;
    BroadcastMixer &operator=(const BroadcastMixer &) = delete;

    /// Имя узла в графе. По нему BroadcastRouter находит его порты.
    static const char *nodeName();

    bool start(QString *error = nullptr);
    void stop();
    bool isRunning() const { return m_filter != nullptr; }

    /// Уровень эфира, 0…150 %. Применяется к проходящему звуку.
    void setLevel(int percent);

    /// Обратный вызов PipeWire. Публичный по необходимости: его адрес
    /// берёт таблица событий, живущая вне класса.
    static void onProcess(void *data, ::spa_io_position *position);

    /// Пиковый уровень с прошлого запроса, 0…1. Читать из потока
    /// интерфейса: значение публикуется атомарно и обнуляется при чтении,
    /// чтобы показометр падал, когда звук кончился.
    float takePeak();

private:
    pw_thread_loop *m_loop   = nullptr;
    pw_filter      *m_filter = nullptr;

    /// Порты. Моно на канал — так устроены DSP-порты PipeWire.
    void *m_in[2]  = {nullptr, nullptr};
    void *m_out[2] = {nullptr, nullptr};

    /// Читается в realtime-потоке на каждом кванте, поэтому атомик, а не
    /// просто число: обычная запись из интерфейса могла бы попасть в
    /// середину чтения.
    std::atomic<float> m_gain{1.0f};
    std::atomic<float> m_peak{0.0f};
};

} // namespace sp
