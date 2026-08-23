#pragma once

#include "audio/AudioData.h"

#include <atomic>
#include <string>

struct AVFormatContext;
struct AVCodecContext;
struct AVPacket;
struct AVFrame;
struct SwrContext;

namespace sp {

/// Декодирует любой поддерживаемый ffmpeg файл в формат движка
/// (48 кГц, стерео, s16) и попутно считает пики вейвформы.
///
/// Формат определяется по содержимому, а не по расширению, поэтому файлы
/// без расширения (вроде «Driving in my car RUS») читаются нормально.
class Decoder {
public:
    Decoder();
    ~Decoder();

    Decoder(const Decoder &) = delete;
    Decoder &operator=(const Decoder &) = delete;

    /// Открывает файл и вычитывает заголовки. Ничего не декодирует.
    bool open(const std::string &path, std::string *error = nullptr);

    /// Оценка длины в кадрах на 48 кГц по данным контейнера.
    /// Для VBR-mp3 может слегка врать — буфер выделяется с запасом,
    /// а точная длина проставляется по факту в конце декодирования.
    int64_t estimatedFrames() const { return m_estimatedFrames; }

    /// Выделяет буфер и декодирует файл целиком, двигая availableFrames
    /// по мере готовности. Блокирующий вызов — запускать в рабочем потоке.
    ///
    /// `cancel` проверяется между пакетами: снятый с очереди звук
    /// перестаёт декодироваться сразу, а не дочитывается впустую.
    void run(const AudioDataPtr &data, const std::atomic<bool> &cancel);

private:
    void appendSamples(const AudioDataPtr &data, const int16_t *src, int frames);
    void close();

    AVFormatContext *m_fmt   = nullptr;
    AVCodecContext  *m_codec = nullptr;
    AVPacket        *m_packet = nullptr;
    AVFrame         *m_frame  = nullptr;
    SwrContext      *m_swr    = nullptr;

    int     m_streamIndex    = -1;
    int64_t m_estimatedFrames = 0;

    // Незакрытый блок пиков между вызовами appendSamples.
    int64_t m_peakBlockPos = 0;
    int16_t m_peakMin = 0;
    int16_t m_peakMax = 0;

    // Куда писать следующий кадр.
    int64_t m_writePos = 0;
};

} // namespace sp
