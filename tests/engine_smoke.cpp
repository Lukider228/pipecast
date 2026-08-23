// Проверка аудиодвижка без интерфейса.
//
//   engine_smoke <файл> [секунды]
//
// Декодирует файл, играет его в оба выхода и печатает, что происходит:
// подключились ли потоки, как быстро декодер обгоняет воспроизведение,
// двигается ли позиция. Полезно, когда надо понять, виноват ли движок
// или роутинг PipeWire.

#include "audio/AudioEngine.h"
#include "audio/Decoder.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

using namespace std::chrono_literals;

int main(int argc, char **argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "использование: engine_smoke <аудиофайл> [секунды]\n");
        return 2;
    }

    const std::string path = argv[1];
    const double playSeconds = (argc > 2) ? std::stod(argv[2]) : 3.0;

    // --- декодирование -----------------------------------------------------
    sp::Decoder decoder;
    std::string error;
    if (!decoder.open(path, &error)) {
        std::fprintf(stderr, "не открылся файл: %s\n", error.c_str());
        return 1;
    }

    std::printf("файл:       %s\n", path.c_str());
    std::printf("длина:      %.1f с (по заголовку)\n",
                decoder.estimatedFrames() / double(sp::kSampleRate));

    auto data = std::make_shared<sp::AudioData>();
    std::atomic<bool> cancel{false};

    const auto decodeStart = std::chrono::steady_clock::now();
    std::thread worker([&] { decoder.run(data, cancel); });

    // Ждём первые полсекунды звука — ровно так же, как это делает
    // интерфейс перед мгновенным стартом длинного файла.
    while (data->availableFrames() < sp::kSampleRate / 2 && !data->isComplete()) {
        std::this_thread::sleep_for(1ms);
    }
    const auto firstAudio = std::chrono::steady_clock::now();
    std::printf("готов к игре через %.0f мс после старта декодера\n",
                std::chrono::duration<double, std::milli>(firstAudio - decodeStart).count());

    // --- движок ------------------------------------------------------------
    sp::AudioEngine engine;
    if (!engine.start(true, &error)) {
        std::fprintf(stderr, "движок не запустился: %s\n", error.c_str());
        cancel = true;
        worker.join();
        return 1;
    }

    std::this_thread::sleep_for(300ms); // даём потокам подключиться

    std::printf("поток в микрофон:  %s\n", engine.micStreamConnected() ? "подключён" : "НЕ подключён");
    std::printf("поток в наушники:  %s\n", engine.monitorStreamConnected() ? "подключён" : "НЕ подключён");

    engine.setVolume(sp::Output::Mic, 1.0f);
    engine.setVolume(sp::Output::Monitor, 1.0f);

    const uint64_t voice = engine.play(data, 0, 1.0f);
    std::printf("играю голос #%llu…\n", static_cast<unsigned long long>(voice));

    const auto deadline = std::chrono::steady_clock::now()
                        + std::chrono::milliseconds(int(playSeconds * 1000));

    while (std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(500ms);
        const int64_t pos = engine.position(voice);
        std::printf("  позиция %6.2f с | декодировано %6.2f с%s\n",
                    pos < 0 ? -1.0 : pos / double(sp::kSampleRate),
                    data->availableFrames() / double(sp::kSampleRate),
                    data->isComplete() ? " (декодирование завершено)" : "");
        engine.collectGarbage();
        if (pos < 0) {
            std::printf("  голос отыграл до конца\n");
            break;
        }
    }

    std::printf("останавливаю…\n");
    engine.stopAll();
    std::this_thread::sleep_for(200ms);
    engine.collectGarbage();
    engine.stop();

    cancel = true;
    worker.join();

    std::printf("память под звук: %.1f МБ\n", data->memoryBytes() / 1048576.0);
    std::printf("пиков вейвформы: %zu\n", data->peakCount());
    std::printf("готово\n");
    return 0;
}
