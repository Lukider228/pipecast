#pragma once

#include "audio/AudioData.h"

#include <atomic>
#include <functional>
#include <string>

struct AVFormatContext;
struct AVCodecContext;
struct AVPacket;
struct AVFrame;
struct SwrContext;

namespace sp {

/// Decodes any file ffmpeg supports into the engine's format (48 kHz,
/// stereo, s16) and computes the waveform peaks along the way.
///
/// The format is determined from the contents rather than the extension,
/// so files with no extension (like "Driving in my car RUS") read just
/// fine.
class Decoder {
public:
    Decoder();
    ~Decoder();

    Decoder(const Decoder &) = delete;
    Decoder &operator=(const Decoder &) = delete;

    /// Opens the file and reads the headers. Decodes nothing.
    bool open(const std::string &path, std::string *error = nullptr);

    /// The length estimated in 48 kHz frames from the container's data.
    /// For VBR mp3 it may lie a little — the buffer is allocated with room
    /// to spare, and the exact length is set from the facts once decoding
    /// finishes.
    int64_t estimatedFrames() const { return m_estimatedFrames; }

    /// Allocates the buffer and decodes the whole file, advancing
    /// availableFrames as it goes. A blocking call — run it on a worker
    /// thread.
    ///
    /// `cancel` is checked between packets: a sound taken off the queue
    /// stops being decoded at once instead of being read to the end for
    /// nothing.
    void run(const AudioDataPtr &data, const std::atomic<bool> &cancel);

    /// Interleaved stereo frames, piece by piece.
    using Sink = std::function<void(const int16_t *samples, int frames)>;

    /// Decodes the whole file into `sink` and keeps nothing. For whoever
    /// needs to look at a sound rather than play it: an hour-long mix takes
    /// 700 MB as samples and a few kilobytes as a picture.
    /// Returns false if the work was cancelled.
    bool pump(const Sink &sink, const std::atomic<bool> &cancel);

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

    // The unfinished peak block carried between appendSamples calls.
    int64_t m_peakBlockPos = 0;
    int16_t m_peakMin = 0;
    int16_t m_peakMax = 0;
    int64_t m_peakEnergy = 0;

    void publishPeak(const AudioDataPtr &data);

    // Where the next frame goes.
    int64_t m_writePos = 0;
};

} // namespace sp
