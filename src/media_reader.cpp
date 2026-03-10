#include "media_reader.h"
#include <cstring>

MediaReader::MediaReader()
{
    av_log_set_level(AV_LOG_FATAL);
}

MediaReader::~MediaReader()
{
    close();
}

void MediaReader::close()
{
    if (m_swsCtx)     { sws_freeContext(m_swsCtx); m_swsCtx = nullptr; }
    if (m_swrCtx)     { swr_free(&m_swrCtx); }
    if (m_frame)      { av_frame_free(&m_frame); }
    if (m_audioFrame) { av_frame_free(&m_audioFrame); }
    if (m_packet)     { av_packet_free(&m_packet); }
    if (m_videoCodecCtx) { avcodec_free_context(&m_videoCodecCtx); }
    if (m_audioCodecCtx) { avcodec_free_context(&m_audioCodecCtx); }
    if (m_fmtCtx)     { avformat_close_input(&m_fmtCtx); }
}

bool MediaReader::open(const std::string& path, std::string& outError)
{
    int ret = avformat_open_input(&m_fmtCtx, path.c_str(), nullptr, nullptr);
    if (ret < 0)
    {
        char errbuf[256];
        av_strerror(ret, errbuf, sizeof(errbuf));
        outError = std::string("Cannot open file: ") + errbuf;
        return false;
    }

    if (avformat_find_stream_info(m_fmtCtx, nullptr) < 0)
    {
        outError = "Cannot read stream info";
        return false;
    }

    // Video stream
    m_videoStreamIdx = av_find_best_stream(m_fmtCtx, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (m_videoStreamIdx < 0)
    {
        outError = "No video stream found";
        return false;
    }

    AVStream* vs = m_fmtCtx->streams[m_videoStreamIdx];
    const AVCodec* vcodec = avcodec_find_decoder(vs->codecpar->codec_id);
    if (!vcodec)
    {
        outError = "Unsupported video codec";
        return false;
    }

    m_videoCodecCtx = avcodec_alloc_context3(vcodec);
    avcodec_parameters_to_context(m_videoCodecCtx, vs->codecpar);
    if (avcodec_open2(m_videoCodecCtx, vcodec, nullptr) < 0)
    {
        outError = "Cannot open video decoder";
        return false;
    }

    m_info.width = m_videoCodecCtx->width;
    m_info.height = m_videoCodecCtx->height;

    if (vs->avg_frame_rate.den > 0 && vs->avg_frame_rate.num > 0)
        m_info.fps = av_q2d(vs->avg_frame_rate);
    else if (vs->r_frame_rate.den > 0 && vs->r_frame_rate.num > 0)
        m_info.fps = av_q2d(vs->r_frame_rate);

    if (m_fmtCtx->duration > 0)
        m_info.durationSeconds = static_cast<double>(m_fmtCtx->duration) / AV_TIME_BASE;

    const AVCodecDescriptor* desc = avcodec_descriptor_get(vs->codecpar->codec_id);
    m_info.codec = desc ? desc->name : "unknown";

    // swscale context is created lazily on first decoded frame so we can
    // read the actual colorspace/range metadata from the frame itself.

    // Audio stream (optional)
    m_audioStreamIdx = av_find_best_stream(m_fmtCtx, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    m_info.hasAudio = (m_audioStreamIdx >= 0);

    if (m_info.hasAudio)
    {
        AVStream* as = m_fmtCtx->streams[m_audioStreamIdx];
        const AVCodec* acodec = avcodec_find_decoder(as->codecpar->codec_id);
        if (acodec)
        {
            m_audioCodecCtx = avcodec_alloc_context3(acodec);
            avcodec_parameters_to_context(m_audioCodecCtx, as->codecpar);
            if (avcodec_open2(m_audioCodecCtx, acodec, nullptr) < 0)
            {
                avcodec_free_context(&m_audioCodecCtx);
                m_info.hasAudio = false;
            }
            else
            {
                m_info.audioChannels = m_audioCodecCtx->ch_layout.nb_channels;
                m_info.audioSampleRate = 48000;

                AVChannelLayout outLayout = m_audioCodecCtx->ch_layout;
                ret = swr_alloc_set_opts2(&m_swrCtx,
                    &outLayout, AV_SAMPLE_FMT_S16, 48000,
                    &m_audioCodecCtx->ch_layout, m_audioCodecCtx->sample_fmt, m_audioCodecCtx->sample_rate,
                    0, nullptr);
                if (ret < 0 || swr_init(m_swrCtx) < 0)
                {
                    swr_free(&m_swrCtx);
                    avcodec_free_context(&m_audioCodecCtx);
                    m_info.hasAudio = false;
                }
            }
        }
        else
        {
            m_info.hasAudio = false;
        }
    }

    m_frame = av_frame_alloc();
    m_audioFrame = av_frame_alloc();
    m_packet = av_packet_alloc();

    return true;
}

void MediaReader::drainAudio(AudioChunk& pendingAudio)
{
    if (!m_audioCodecCtx || !m_swrCtx)
        return;

    pendingAudio.channels = m_info.audioChannels;
    pendingAudio.sampleRate = m_info.audioSampleRate;

    while (true)
    {
        int ret = avcodec_receive_frame(m_audioCodecCtx, m_audioFrame);
        if (ret != 0)
            break;

        int outSamples = swr_get_out_samples(m_swrCtx, m_audioFrame->nb_samples);
        if (outSamples <= 0)
            continue;

        std::vector<int16_t> tmp(outSamples * m_info.audioChannels);
        uint8_t* outBuf[1] = { reinterpret_cast<uint8_t*>(tmp.data()) };

        int converted = swr_convert(m_swrCtx,
            outBuf, outSamples,
            (const uint8_t**)m_audioFrame->extended_data, m_audioFrame->nb_samples);

        if (converted > 0)
        {
            size_t count = static_cast<size_t>(converted) * m_info.audioChannels;
            pendingAudio.samples.insert(pendingAudio.samples.end(), tmp.begin(), tmp.begin() + count);
        }
    }
}

bool MediaReader::readVideoFrame(VideoFrame& outFrame, AudioChunk& pendingAudio)
{
    if (m_videoEof)
        return false;

    while (true)
    {
        int ret = avcodec_receive_frame(m_videoCodecCtx, m_frame);
        if (ret == 0)
            break;

        if (ret == AVERROR_EOF)
        {
            m_videoEof = true;
            return false;
        }

        if (ret != AVERROR(EAGAIN))
            return false;

        // Read packets until we feed the video decoder
        bool gotVideoPacket = false;
        while (!gotVideoPacket)
        {
            ret = av_read_frame(m_fmtCtx, m_packet);
            if (ret < 0)
            {
                // EOF — flush video decoder
                avcodec_send_packet(m_videoCodecCtx, nullptr);
                ret = avcodec_receive_frame(m_videoCodecCtx, m_frame);
                if (ret == 0)
                    goto have_frame;
                m_videoEof = true;
                return false;
            }

            if (m_packet->stream_index == m_videoStreamIdx)
            {
                avcodec_send_packet(m_videoCodecCtx, m_packet);
                av_packet_unref(m_packet);
                gotVideoPacket = true;
            }
            else if (m_packet->stream_index == m_audioStreamIdx && m_audioCodecCtx)
            {
                avcodec_send_packet(m_audioCodecCtx, m_packet);
                av_packet_unref(m_packet);
                drainAudio(pendingAudio);
            }
            else
            {
                av_packet_unref(m_packet);
            }
        }
    }

have_frame:
    // Drain any remaining audio frames from the decoder
    drainAudio(pendingAudio);

    // Create swscale context on first frame using actual colorspace metadata
    if (!m_swsCtx)
    {
        m_swsCtx = sws_getContext(
            m_info.width, m_info.height, static_cast<AVPixelFormat>(m_frame->format),
            m_info.width, m_info.height, AV_PIX_FMT_UYVY422,
            SWS_BILINEAR, nullptr, nullptr, nullptr);

        if (m_swsCtx)
        {
            // Determine source colorspace from the frame
            int srcColorspace = SWS_CS_DEFAULT;
            if (m_frame->colorspace == AVCOL_SPC_BT709)
                srcColorspace = SWS_CS_ITU709;
            else if (m_frame->colorspace == AVCOL_SPC_BT470BG || m_frame->colorspace == AVCOL_SPC_SMPTE170M)
                srcColorspace = SWS_CS_ITU601;
            else if (m_frame->colorspace == AVCOL_SPC_SMPTE240M)
                srcColorspace = SWS_CS_SMPTE240M;
            else if (m_info.height >= 720)
                srcColorspace = SWS_CS_ITU709;
            else
                srcColorspace = SWS_CS_ITU601;

            // UYVY output is always TV/limited range for SDI
            int dstColorspace = srcColorspace;

            int srcRange = (m_frame->color_range == AVCOL_RANGE_JPEG) ? 1 : 0;
            int dstRange = 0;  // SDI is always limited range

            int dummy;
            int brightness, contrast, saturation;
            sws_getColorspaceDetails(m_swsCtx,
                (int**)&dummy, &dummy, (int**)&dummy, &dummy,
                &brightness, &contrast, &saturation);

            sws_setColorspaceDetails(m_swsCtx,
                sws_getCoefficients(srcColorspace), srcRange,
                sws_getCoefficients(dstColorspace), dstRange,
                brightness, contrast, saturation);

            const char* csName = "unknown";
            if (srcColorspace == SWS_CS_ITU709) csName = "BT.709";
            else if (srcColorspace == SWS_CS_ITU601) csName = "BT.601";
            else if (srcColorspace == SWS_CS_SMPTE240M) csName = "SMPTE 240M";
            fprintf(stderr, "Color: %s, %s range -> SDI limited range\n",
                    csName, srcRange ? "full" : "limited");
        }
    }

    if (!m_swsCtx)
        return false;

    // Convert to UYVY
    int uyvyRowBytes = m_info.width * 2;
    outFrame.width = m_info.width;
    outFrame.height = m_info.height;
    outFrame.rowBytes = uyvyRowBytes;
    outFrame.data.resize(uyvyRowBytes * m_info.height);

    uint8_t* dstSlice[1] = { outFrame.data.data() };
    int dstStride[1] = { uyvyRowBytes };

    sws_scale(m_swsCtx,
        m_frame->data, m_frame->linesize,
        0, m_info.height,
        dstSlice, dstStride);

    return true;
}

bool MediaReader::seekToStart()
{
    if (av_seek_frame(m_fmtCtx, -1, 0, AVSEEK_FLAG_BACKWARD) < 0)
        return false;

    if (m_videoCodecCtx)
        avcodec_flush_buffers(m_videoCodecCtx);
    if (m_audioCodecCtx)
        avcodec_flush_buffers(m_audioCodecCtx);
    if (m_swrCtx)
        swr_init(m_swrCtx);

    m_videoEof = false;

    return true;
}
