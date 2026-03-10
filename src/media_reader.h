#pragma once

#include <string>
#include <vector>
#include <cstdint>

extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
}

struct MediaInfo
{
    int width = 0;
    int height = 0;
    double fps = 0.0;
    double durationSeconds = 0.0;
    bool hasAudio = false;
    std::string codec;
    int audioSampleRate = 0;
    int audioChannels = 0;
};

struct VideoFrame
{
    std::vector<uint8_t> data;
    int width = 0;
    int height = 0;
    int rowBytes = 0;
};

struct AudioChunk
{
    std::vector<int16_t> samples;
    int channels = 0;
    int sampleRate = 0;
};

class MediaReader
{
public:
    MediaReader();
    ~MediaReader();

    bool open(const std::string& path, std::string& outError);
    void close();

    const MediaInfo& info() const { return m_info; }

    // Decode next video frame, converting to UYVY (bmdFormat8BitYUV).
    // Any audio packets encountered during reading are decoded and
    // appended to pendingAudio.
    bool readVideoFrame(VideoFrame& outFrame, AudioChunk& pendingAudio);

    bool seekToStart();

private:
    void drainAudio(AudioChunk& pendingAudio);

    AVFormatContext* m_fmtCtx = nullptr;
    AVCodecContext* m_videoCodecCtx = nullptr;
    AVCodecContext* m_audioCodecCtx = nullptr;
    SwsContext* m_swsCtx = nullptr;
    SwrContext* m_swrCtx = nullptr;
    AVFrame* m_frame = nullptr;
    AVFrame* m_audioFrame = nullptr;
    AVPacket* m_packet = nullptr;

    int m_videoStreamIdx = -1;
    int m_audioStreamIdx = -1;

    MediaInfo m_info;

    bool m_videoEof = false;
};
