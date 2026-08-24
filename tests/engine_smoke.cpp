// A check of the audio engine without the interface.
//
//   engine_smoke <file> [seconds]
//
// Decodes a file, plays it into both outputs and prints what is going on:
// whether the streams connected, how fast the decoder outruns playback,
// whether the position moves. Useful when you need to tell whether the
// engine or PipeWire's routing is at fault.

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
        std::fprintf(stderr, "usage: engine_smoke <audio file> [seconds]\n");
        return 2;
    }

    const std::string path = argv[1];
    const double playSeconds = (argc > 2) ? std::stod(argv[2]) : 3.0;

    // --- decoding ----------------------------------------------------------
    sp::Decoder decoder;
    std::string error;
    if (!decoder.open(path, &error)) {
        std::fprintf(stderr, "the file did not open: %s\n", error.c_str());
        return 1;
    }

    std::printf("file:       %s\n", path.c_str());
    std::printf("length:     %.1f s (from the header)\n",
                decoder.estimatedFrames() / double(sp::kSampleRate));

    auto data = std::make_shared<sp::AudioData>();
    std::atomic<bool> cancel{false};

    const auto decodeStart = std::chrono::steady_clock::now();
    std::thread worker([&] { decoder.run(data, cancel); });

    // We wait for the first half-second of audio — exactly as the
    // interface does before the instant start of a long file.
    while (data->availableFrames() < sp::kSampleRate / 2 && !data->isComplete()) {
        std::this_thread::sleep_for(1ms);
    }
    const auto firstAudio = std::chrono::steady_clock::now();
    std::printf("ready to play %.0f ms after the decoder started\n",
                std::chrono::duration<double, std::milli>(firstAudio - decodeStart).count());

    // --- the engine --------------------------------------------------------
    sp::AudioEngine engine;
    if (!engine.start(true, &error)) {
        std::fprintf(stderr, "the engine did not start: %s\n", error.c_str());
        cancel = true;
        worker.join();
        return 1;
    }

    std::this_thread::sleep_for(300ms); // let the streams connect

    std::printf("stream to microphone: %s\n", engine.micStreamConnected() ? "connected" : "NOT connected");
    std::printf("stream to headphones: %s\n", engine.monitorStreamConnected() ? "connected" : "NOT connected");

    engine.setVolume(sp::Output::Mic, 1.0f);
    engine.setVolume(sp::Output::Monitor, 1.0f);

    const uint64_t voice = engine.play(data, 0, 1.0f);
    std::printf("playing voice #%llu…\n", static_cast<unsigned long long>(voice));

    const auto deadline = std::chrono::steady_clock::now()
                        + std::chrono::milliseconds(int(playSeconds * 1000));

    while (std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(500ms);
        const int64_t pos = engine.position(voice);
        std::printf("  position %6.2f s | decoded %6.2f s%s\n",
                    pos < 0 ? -1.0 : pos / double(sp::kSampleRate),
                    data->availableFrames() / double(sp::kSampleRate),
                    data->isComplete() ? " (decoding finished)" : "");
        engine.collectGarbage();
        if (pos < 0) {
            std::printf("  the voice played to the end\n");
            break;
        }
    }

    std::printf("stopping…\n");
    engine.stopAll();
    std::this_thread::sleep_for(200ms);
    engine.collectGarbage();
    engine.stop();

    cancel = true;
    worker.join();

    std::printf("memory for the sound: %.1f MB\n", data->memoryBytes() / 1048576.0);
    std::printf("waveform peaks: %zu\n", data->peakCount());
    std::printf("done\n");
    return 0;
}
