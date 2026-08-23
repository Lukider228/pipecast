#include "audio/Decoder.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/log.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
}

#include <algorithm>
#include <cstring>
#include <vector>

namespace sp {
namespace {

std::string avError(int code)
{
    char buf[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror(code, buf, sizeof(buf));
    return buf;
}

/// Запас поверх заявленной контейнером длины. VBR-mp3 и файлы с битым
/// заголовком регулярно декодируются чуть длиннее, чем обещали, а
/// перевыделять буфер во время игры нельзя — realtime-поток держит на
/// него указатель. Дешевле сразу взять с запасом.
constexpr int64_t kSlackFrames = 2 * kSampleRate;

} // namespace

Decoder::Decoder()
{
    // ffmpeg по умолчанию сыплет в stderr предупреждениями вроде
    // «Could not update timestamps for skipped samples» на каждом втором
    // mp3. На воспроизведение это не влияет, а вывод забивает — оставляем
    // только настоящие ошибки.
    static const bool logLevelSet = [] {
        av_log_set_level(AV_LOG_ERROR);
        return true;
    }();
    (void)logLevelSet;
}

Decoder::~Decoder()
{
    close();
}

void Decoder::close()
{
    if (m_swr) {
        swr_free(&m_swr);
    }
    if (m_frame) {
        av_frame_free(&m_frame);
    }
    if (m_packet) {
        av_packet_free(&m_packet);
    }
    if (m_codec) {
        avcodec_free_context(&m_codec);
    }
    if (m_fmt) {
        avformat_close_input(&m_fmt);
    }
    m_streamIndex = -1;
}

bool Decoder::open(const std::string &path, std::string *error)
{
    auto fail = [&](const std::string &msg) {
        if (error) {
            *error = msg;
        }
        close();
        return false;
    };

    int rc = avformat_open_input(&m_fmt, path.c_str(), nullptr, nullptr);
    if (rc < 0) {
        return fail("не удалось открыть файл: " + avError(rc));
    }

    rc = avformat_find_stream_info(m_fmt, nullptr);
    if (rc < 0) {
        return fail("не удалось разобрать поток: " + avError(rc));
    }

    const AVCodec *codec = nullptr;
    m_streamIndex = av_find_best_stream(m_fmt, AVMEDIA_TYPE_AUDIO, -1, -1, &codec, 0);
    if (m_streamIndex < 0 || !codec) {
        return fail("в файле нет аудиодорожки");
    }

    AVStream *stream = m_fmt->streams[m_streamIndex];

    m_codec = avcodec_alloc_context3(codec);
    if (!m_codec) {
        return fail("нет памяти под декодер");
    }

    rc = avcodec_parameters_to_context(m_codec, stream->codecpar);
    if (rc < 0) {
        return fail("не удалось настроить декодер: " + avError(rc));
    }

    // Декодирование одного файла и так уходит в отдельный поток, но на
    // часовом миксе многопоточность внутри кодека ещё раза в три ускоряет
    // прогрев — файл догоняет realtime задолго до того, как он понадобится.
    m_codec->thread_count = 0;

    rc = avcodec_open2(m_codec, codec, nullptr);
    if (rc < 0) {
        return fail("не удалось открыть декодер: " + avError(rc));
    }

    // Некоторые контейнеры не сообщают раскладку каналов — подставляем
    // разумную по их числу, иначе swresample откажется работать.
    if (m_codec->ch_layout.order == AV_CHANNEL_ORDER_UNSPEC) {
        av_channel_layout_default(&m_codec->ch_layout, m_codec->ch_layout.nb_channels);
    }

    AVChannelLayout outLayout = AV_CHANNEL_LAYOUT_STEREO;
    rc = swr_alloc_set_opts2(&m_swr,
                             &outLayout, AV_SAMPLE_FMT_S16, kSampleRate,
                             &m_codec->ch_layout, m_codec->sample_fmt, m_codec->sample_rate,
                             0, nullptr);
    if (rc < 0 || !m_swr) {
        return fail("не удалось настроить ресемплер: " + avError(rc));
    }

    rc = swr_init(m_swr);
    if (rc < 0) {
        return fail("не удалось запустить ресемплер: " + avError(rc));
    }

    m_packet = av_packet_alloc();
    m_frame  = av_frame_alloc();
    if (!m_packet || !m_frame) {
        return fail("нет памяти под буферы декодера");
    }

    // Длительность: сначала пробуем дорожку, потом контейнер целиком.
    int64_t durationUs = 0;
    if (stream->duration > 0 && stream->time_base.den > 0) {
        durationUs = av_rescale_q(stream->duration, stream->time_base, AV_TIME_BASE_Q);
    } else if (m_fmt->duration > 0) {
        durationUs = m_fmt->duration;
    }

    if (durationUs > 0) {
        m_estimatedFrames = av_rescale(durationUs, kSampleRate, AV_TIME_BASE);
    } else {
        // Длительность неизвестна (поток без заголовка). Берём минуту —
        // если файл окажется длиннее, лишнее просто не влезет, но
        // воспроизведение не сломается.
        m_estimatedFrames = 60 * kSampleRate;
    }

    return true;
}

void Decoder::appendSamples(const AudioDataPtr &data, const int16_t *src, int frames)
{
    const int64_t capacityFrames = static_cast<int64_t>(data->m_sampleCapacity) / kChannels;
    frames = static_cast<int>(std::min<int64_t>(frames, capacityFrames - m_writePos));
    if (frames <= 0) {
        return;
    }

    std::memcpy(data->m_samples.get() + m_writePos * kChannels,
                src,
                static_cast<size_t>(frames) * kChannels * sizeof(int16_t));

    // Пики считаем здесь же, по горячим данным — отдельный проход по
    // сотням мегабайт стоил бы дороже, чем само декодирование.
    for (int i = 0; i < frames; ++i) {
        const int16_t l = src[i * kChannels];
        const int16_t r = src[i * kChannels + 1];
        m_peakMin = std::min({m_peakMin, l, r});
        m_peakMax = std::max({m_peakMax, l, r});

        if (++m_peakBlockPos == kPeakBlock) {
            const size_t n = data->m_peakCount.load(std::memory_order_relaxed);
            if (n < data->m_peakCapacity) {
                data->m_peaks[n] = Peak{m_peakMin, m_peakMax};
                data->m_peakCount.store(n + 1, std::memory_order_release);
            }
            m_peakBlockPos = 0;
            m_peakMin = 0;
            m_peakMax = 0;
        }
    }

    m_writePos += frames;

    // Публикуем новую границу последней: всё, что ниже неё, уже записано.
    data->m_availableFrames.store(m_writePos, std::memory_order_release);
}

void Decoder::run(const AudioDataPtr &data, const std::atomic<bool> &cancel)
{
    if (!m_fmt || !m_codec) {
        data->m_failed.store(true, std::memory_order_release);
        data->m_complete.store(true, std::memory_order_release);
        return;
    }

    const int64_t capacityFrames = m_estimatedFrames + kSlackFrames;

    // Единственное выделение памяти под звук. Дальше указатели неизменны,
    // и realtime-поток может читать их без всяких блокировок.
    //
    // make_unique_for_overwrite, а не resize/assign: обнуление буфера на
    // часовом файле — это 700 МБ записи, четверть секунды на ровном месте.
    // Мусор в хвосте никому не виден, потому что читают только ниже
    // availableFrames.
    data->m_sampleCapacity = static_cast<size_t>(capacityFrames) * kChannels;
    data->m_samples = std::make_unique_for_overwrite<int16_t[]>(data->m_sampleCapacity);

    data->m_peakCapacity = static_cast<size_t>(capacityFrames / kPeakBlock) + 2;
    data->m_peaks = std::make_unique_for_overwrite<Peak[]>(data->m_peakCapacity);

    data->m_totalFrames = m_estimatedFrames;

    std::vector<int16_t> out;
    bool eof = false;

    while (!eof && !cancel.load(std::memory_order_relaxed)) {
        int rc = av_read_frame(m_fmt, m_packet);
        if (rc == AVERROR_EOF) {
            eof = true;
            avcodec_send_packet(m_codec, nullptr); // сливаем хвост декодера
        } else if (rc < 0) {
            break;
        } else if (m_packet->stream_index != m_streamIndex) {
            av_packet_unref(m_packet);
            continue;
        } else {
            rc = avcodec_send_packet(m_codec, m_packet);
            av_packet_unref(m_packet);
            if (rc < 0 && rc != AVERROR(EAGAIN)) {
                break;
            }
        }

        while (true) {
            rc = avcodec_receive_frame(m_codec, m_frame);
            if (rc == AVERROR(EAGAIN) || rc == AVERROR_EOF) {
                break;
            }
            if (rc < 0) {
                eof = true;
                break;
            }

            const int maxOut = swr_get_out_samples(m_swr, m_frame->nb_samples);
            if (maxOut < 0) {
                break;
            }

            out.resize(static_cast<size_t>(maxOut) * kChannels);
            auto *outPtr = reinterpret_cast<uint8_t *>(out.data());

            const int produced = swr_convert(m_swr,
                                             &outPtr, maxOut,
                                             const_cast<const uint8_t **>(m_frame->extended_data),
                                             m_frame->nb_samples);
            if (produced > 0) {
                appendSamples(data, out.data(), produced);
            }
            av_frame_unref(m_frame);
        }
    }

    // Дренируем то, что осталось внутри ресемплера.
    if (!cancel.load(std::memory_order_relaxed)) {
        while (true) {
            const int pending = swr_get_out_samples(m_swr, 0);
            if (pending <= 0) {
                break;
            }
            out.resize(static_cast<size_t>(pending) * kChannels);
            auto *outPtr = reinterpret_cast<uint8_t *>(out.data());
            const int produced = swr_convert(m_swr, &outPtr, pending, nullptr, 0);
            if (produced <= 0) {
                break;
            }
            appendSamples(data, out.data(), produced);
        }
    }

    // Незакрытый хвостовой блок пиков — чтобы вейвформа не обрывалась
    // раньше конца дорожки.
    if (m_peakBlockPos > 0) {
        const size_t n = data->m_peakCount.load(std::memory_order_relaxed);
        if (n < data->m_peakCapacity) {
            data->m_peaks[n] = Peak{m_peakMin, m_peakMax};
            data->m_peakCount.store(n + 1, std::memory_order_release);
        }
        m_peakBlockPos = 0;
    }

    // Реальная длина известна только сейчас: заявленная контейнером могла
    // и завышать, и занижать.
    data->m_totalFrames = m_writePos;
    data->m_availableFrames.store(m_writePos, std::memory_order_release);

    if (m_writePos == 0) {
        data->m_failed.store(true, std::memory_order_release);
    }
    data->m_complete.store(true, std::memory_order_release);
}

} // namespace sp
