#include "decklink_output.h"

#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <cmath>

DeckLinkOutput::DeckLinkOutput() {}

DeckLinkOutput::~DeckLinkOutput()
{
    m_stopRequested = true;
    m_frameConsumed.notify_all();
    if (m_decodeThread.joinable())
        m_decodeThread.join();

    if (m_displayMode) m_displayMode->Release();
    if (m_deckLinkOutput) m_deckLinkOutput->Release();
    if (m_deckLink) m_deckLink->Release();
}

// --- Static helpers ---

bool DeckLinkOutput::listDevices(std::vector<DeckLinkDeviceInfo>& outDevices, std::string& outError)
{
    IDeckLinkIterator* iterator = CreateDeckLinkIteratorInstance();
    if (!iterator)
    {
        outError = "DeckLink driver not found. Is Blackmagic Desktop Video installed?";
        return false;
    }

    IDeckLink* deckLink = nullptr;
    int idx = 0;
    while (iterator->Next(&deckLink) == S_OK)
    {
        DeckLinkDeviceInfo info;
        info.index = idx;

        const char* nameStr = nullptr;
        if (deckLink->GetDisplayName(&nameStr) == S_OK && nameStr)
        {
            info.name = nameStr;
            free(const_cast<char*>(nameStr));
        }
        else
        {
            info.name = "(unknown)";
        }

        outDevices.push_back(info);
        deckLink->Release();
        idx++;
    }

    iterator->Release();
    return true;
}

std::string DeckLinkOutput::recommendMode(int width, int height, double fps)
{
    if (width >= 3840 || height >= 2160)
    {
        if (fps > 50.0) return "2160p50/60 (verify card support)";
        if (fps > 25.0) return "2160p29.97/30";
        return "2160p23.98/24/25";
    }

    if (width >= 1920 || height >= 1080)
    {
        if (fps > 50.0) return "1080p50/60";
        if (fps > 25.0) return "1080p29.97/30";
        return "1080p23.98/24/25";
    }

    return "720p or SD mode";
}

// --- Init ---

bool DeckLinkOutput::init(const PlaybackConfig& config, MediaReader& reader, std::string& outError)
{
    m_config = config;
    m_reader = &reader;

    IDeckLinkIterator* iterator = CreateDeckLinkIteratorInstance();
    if (!iterator)
    {
        outError = "DeckLink driver not found. Is Blackmagic Desktop Video installed?";
        return false;
    }

    IDeckLink* deckLink = nullptr;
    int idx = 0;
    while (iterator->Next(&deckLink) == S_OK)
    {
        if (idx == config.deviceIndex)
        {
            m_deckLink = deckLink;
            break;
        }
        deckLink->Release();
        idx++;
    }
    iterator->Release();

    if (!m_deckLink)
    {
        outError = "DeckLink device index " + std::to_string(config.deviceIndex) + " not found";
        return false;
    }

    IDeckLinkProfileAttributes* attrs = nullptr;
    if (m_deckLink->QueryInterface(IID_IDeckLinkProfileAttributes, (void**)&attrs) == S_OK)
    {
        int64_t ioSupport = 0;
        attrs->GetInt(BMDDeckLinkVideoIOSupport, &ioSupport);
        attrs->Release();

        if (!(ioSupport & bmdDeviceSupportsPlayback))
        {
            outError = "Selected DeckLink device does not support playback";
            return false;
        }
    }

    if (m_deckLink->QueryInterface(IID_IDeckLinkOutput, (void**)&m_deckLinkOutput) != S_OK)
    {
        outError = "Cannot get IDeckLinkOutput interface";
        return false;
    }

    if (!findDisplayMode(outError))
        return false;

    return true;
}

bool DeckLinkOutput::findDisplayMode(std::string& outError)
{
    const MediaInfo& mi = m_reader->info();

    IDeckLinkDisplayModeIterator* modeIter = nullptr;
    if (m_deckLinkOutput->GetDisplayModeIterator(&modeIter) != S_OK)
    {
        outError = "Cannot enumerate display modes";
        return false;
    }

    IDeckLinkDisplayMode* mode = nullptr;
    IDeckLinkDisplayMode* bestMode = nullptr;
    double bestFpsDiff = 1e9;

    while (modeIter->Next(&mode) == S_OK)
    {
        long w = mode->GetWidth();
        long h = mode->GetHeight();

        if (w == mi.width && h == mi.height)
        {
            BMDTimeValue dur, scale;
            mode->GetFrameRate(&dur, &scale);
            double modeFps = (dur > 0) ? static_cast<double>(scale) / dur : 0.0;
            double diff = std::fabs(modeFps - mi.fps);

            if (diff < bestFpsDiff)
            {
                if (bestMode) bestMode->Release();
                bestMode = mode;
                bestFpsDiff = diff;
                mode = nullptr;
            }
        }

        if (mode) mode->Release();
    }
    modeIter->Release();

    if (!bestMode)
    {
        outError = "No matching DeckLink display mode for " +
                   std::to_string(mi.width) + "x" + std::to_string(mi.height) +
                   " @ " + std::to_string(mi.fps) + " fps";
        return false;
    }

    m_displayMode = bestMode;
    m_displayMode->GetFrameRate(&m_frameDuration, &m_frameTimescale);
    m_framesPerSecond = static_cast<unsigned long>(
        (m_frameTimescale + (m_frameDuration - 1)) / m_frameDuration);

    const char* modeName = nullptr;
    m_displayMode->GetName(&modeName);
    if (modeName)
    {
        double modeFps = static_cast<double>(m_frameTimescale) / m_frameDuration;
        fprintf(stderr, "Selected DeckLink mode: %s (%.2f fps)\n", modeName, modeFps);
        free(const_cast<char*>(modeName));
    }

    bool supported = false;
    m_deckLinkOutput->DoesSupportVideoMode(
        bmdVideoConnectionUnspecified,
        m_displayMode->GetDisplayMode(),
        bmdFormat8BitYUV,
        bmdNoVideoOutputConversion,
        bmdSupportedVideoModeDefault,
        nullptr, &supported);

    if (!supported)
    {
        outError = "DeckLink device does not support UYVY output in the selected mode";
        return false;
    }

    return true;
}

// --- Decode thread ---

void DeckLinkOutput::decodeThreadFunc()
{
    while (!m_stopRequested)
    {
        VideoFrame vf;
        AudioChunk audio;
        bool decoded = m_reader->readVideoFrame(vf, audio);

        if (!decoded)
        {
            if (m_config.loop && m_reader->seekToStart())
                decoded = m_reader->readVideoFrame(vf, audio);
        }

        // Append any decoded audio to the shared buffer
        if (!audio.samples.empty())
        {
            std::lock_guard<std::mutex> lock(m_audioMutex);
            m_audioBuffer.insert(m_audioBuffer.end(), audio.samples.begin(), audio.samples.end());
        }

        if (!decoded)
        {
            m_decoderDone = true;
            m_frameAvailable.notify_all();
            return;
        }

        // Wait if queue is full
        {
            std::unique_lock<std::mutex> lock(m_frameMutex);
            m_frameConsumed.wait(lock, [this] {
                return m_frameQueue.size() < kMaxQueuedFrames || m_stopRequested.load();
            });

            if (m_stopRequested)
                return;

            m_frameQueue.push_back(std::move(vf));
        }
        m_frameAvailable.notify_one();
    }
}

// --- Playback ---

bool DeckLinkOutput::run(std::string& outError)
{
    HRESULT result;
    const MediaInfo& mi = m_reader->info();

    result = m_deckLinkOutput->EnableVideoOutput(m_displayMode->GetDisplayMode(), bmdVideoOutputFlagDefault);
    if (result != S_OK)
    {
        outError = "Failed to enable video output. Is another application using the card?";
        return false;
    }

    bool useAudio = m_config.audio && mi.hasAudio;
    int audioChannels = useAudio ? mi.audioChannels : 0;

    if (useAudio)
    {
        if (audioChannels > 16) audioChannels = 16;
        else if (audioChannels > 8) audioChannels = 16;
        else if (audioChannels > 2) audioChannels = 8;

        result = m_deckLinkOutput->EnableAudioOutput(
            bmdAudioSampleRate48kHz,
            bmdAudioSampleType16bitInteger,
            audioChannels,
            bmdAudioOutputStreamContinuous);

        if (result != S_OK)
        {
            fprintf(stderr, "Warning: Failed to enable audio output, continuing without audio\n");
            useAudio = false;
        }
    }

    m_deckLinkOutput->SetScheduledFrameCompletionCallback(this);
    if (useAudio)
        m_deckLinkOutput->SetAudioCallback(this);

    // Start the decode thread to fill the queue
    m_decoderDone = false;
    m_decodeThread = std::thread(&DeckLinkOutput::decodeThreadFunc, this);

    // Wait for the queue to fill up before starting playback
    {
        std::unique_lock<std::mutex> lock(m_frameMutex);
        m_frameAvailable.wait(lock, [this] {
            return m_frameQueue.size() >= static_cast<size_t>(kPrerollFrames) || m_decoderDone.load();
        });
    }

    if (m_frameQueue.empty())
    {
        outError = "Failed to decode any video frames";
        m_stopRequested = true;
        m_frameConsumed.notify_all();
        if (m_decodeThread.joinable()) m_decodeThread.join();
        m_deckLinkOutput->DisableVideoOutput();
        return false;
    }

    // Schedule preroll frames
    m_totalFramesScheduled = 0;
    m_totalFramesCompleted = 0;
    m_totalFramesDropped = 0;
    m_audioSamplesWritten = 0;

    for (int i = 0; i < kPrerollFrames; i++)
    {
        if (!scheduleNextFrame(true))
            break;
    }

    m_running = true;
    m_stopRequested = false;

    if (useAudio)
    {
        result = m_deckLinkOutput->BeginAudioPreroll();
        if (result != S_OK)
            fprintf(stderr, "Warning: Audio preroll failed\n");
    }
    else
    {
        result = m_deckLinkOutput->StartScheduledPlayback(0, m_frameTimescale, 1.0);
        if (result != S_OK)
        {
            outError = "Failed to start scheduled playback";
            m_running = false;
            m_stopRequested = true;
            m_frameConsumed.notify_all();
            if (m_decodeThread.joinable()) m_decodeThread.join();
            m_deckLinkOutput->DisableVideoOutput();
            return false;
        }
    }

    return true;
}

bool DeckLinkOutput::scheduleNextFrame(bool prerolling)
{
    if (!prerolling && m_stopRequested)
        return false;

    VideoFrame vf;
    {
        std::lock_guard<std::mutex> lock(m_frameMutex);
        if (m_frameQueue.empty())
        {
            if (m_decoderDone)
            {
                m_stopRequested = true;
                return false;
            }
            return false;
        }
        vf = std::move(m_frameQueue.front());
        m_frameQueue.pop_front();
    }
    m_frameConsumed.notify_one();

    IDeckLinkMutableVideoFrame* dlFrame = nullptr;
    int32_t rowBytes = 0;
    m_deckLinkOutput->RowBytesForPixelFormat(bmdFormat8BitYUV, vf.width, &rowBytes);

    HRESULT result = m_deckLinkOutput->CreateVideoFrame(
        vf.width, vf.height, rowBytes,
        bmdFormat8BitYUV, bmdFrameFlagDefault, &dlFrame);

    if (result != S_OK || !dlFrame)
        return false;

    IDeckLinkVideoBuffer* buffer = nullptr;
    if (dlFrame->QueryInterface(IID_IDeckLinkVideoBuffer, (void**)&buffer) == S_OK)
    {
        buffer->StartAccess(bmdBufferAccessWrite);
        void* destBytes = nullptr;
        buffer->GetBytes(&destBytes);
        if (destBytes)
        {
            int copyRowBytes = std::min((int)rowBytes, vf.rowBytes);
            for (int y = 0; y < vf.height; y++)
            {
                memcpy(
                    static_cast<uint8_t*>(destBytes) + y * rowBytes,
                    vf.data.data() + y * vf.rowBytes,
                    copyRowBytes);
            }
        }
        buffer->EndAccess(bmdBufferAccessWrite);
        buffer->Release();
    }

    result = m_deckLinkOutput->ScheduleVideoFrame(
        dlFrame,
        m_totalFramesScheduled * m_frameDuration,
        m_frameDuration,
        m_frameTimescale);

    dlFrame->Release();

    if (result != S_OK)
        return false;

    m_totalFramesScheduled++;
    return true;
}

void DeckLinkOutput::writeAudioSamples()
{
    unsigned int bufferedSamples = 0;
    if (m_deckLinkOutput->GetBufferedAudioSampleFrameCount(&bufferedSamples) != S_OK)
        return;

    if (bufferedSamples >= kAudioWaterLevel)
        return;

    unsigned int samplesToWrite = kAudioWaterLevel - bufferedSamples;

    std::lock_guard<std::mutex> lock(m_audioMutex);
    int channels = m_reader->info().audioChannels;
    if (channels <= 0) return;

    int dlChannels = channels;
    if (dlChannels > 16) dlChannels = 16;
    else if (dlChannels > 8) dlChannels = 16;
    else if (dlChannels > 2) dlChannels = 8;

    size_t availableSamples = (m_audioBuffer.size() - m_audioBufferReadPos) / channels;
    if (availableSamples == 0) return;

    if (samplesToWrite > availableSamples)
        samplesToWrite = availableSamples;

    uint32_t written = 0;
    BMDTimeValue streamTime = static_cast<BMDTimeValue>(m_audioSamplesWritten);

    if (dlChannels == channels)
    {
        m_deckLinkOutput->ScheduleAudioSamples(
            m_audioBuffer.data() + m_audioBufferReadPos,
            samplesToWrite, streamTime, 48000, &written);
    }
    else
    {
        std::vector<int16_t> padded(samplesToWrite * dlChannels, 0);
        int copyChans = std::min(channels, dlChannels);
        const int16_t* src = m_audioBuffer.data() + m_audioBufferReadPos;
        for (unsigned int s = 0; s < samplesToWrite; s++)
        {
            for (int c = 0; c < copyChans; c++)
                padded[s * dlChannels + c] = src[s * channels + c];
        }
        m_deckLinkOutput->ScheduleAudioSamples(
            padded.data(), samplesToWrite, streamTime, 48000, &written);
    }

    m_audioBufferReadPos += written * channels;
    m_audioSamplesWritten += written;

    // Compact buffer periodically
    if (m_audioBufferReadPos > static_cast<size_t>(480000 * channels))
    {
        m_audioBuffer.erase(m_audioBuffer.begin(), m_audioBuffer.begin() + m_audioBufferReadPos);
        m_audioBufferReadPos = 0;
    }
}

void DeckLinkOutput::requestStop()
{
    m_stopRequested = true;
    m_frameConsumed.notify_all();
    if (m_deckLinkOutput)
        m_deckLinkOutput->StopScheduledPlayback(0, nullptr, 0);
}

void DeckLinkOutput::waitUntilStopped()
{
    if (!m_running)
        return;

    {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_stoppedCondition.wait(lock, [this] { return !m_running.load(); });
    }

    m_stopRequested = true;
    m_frameConsumed.notify_all();
    if (m_decodeThread.joinable())
        m_decodeThread.join();

    m_deckLinkOutput->DisableAudioOutput();
    m_deckLinkOutput->DisableVideoOutput();
    m_deckLinkOutput->SetScheduledFrameCompletionCallback(nullptr);
    m_deckLinkOutput->SetAudioCallback(nullptr);

    fprintf(stderr, "\nPlayback stats: %lu frames scheduled, %lu completed, %lu dropped\n",
            m_totalFramesScheduled, m_totalFramesCompleted, m_totalFramesDropped);
}

// --- DeckLink Callbacks ---

HRESULT DeckLinkOutput::ScheduledFrameCompleted(IDeckLinkVideoFrame* /*completedFrame*/, BMDOutputFrameCompletionResult result)
{
    switch (result)
    {
        case bmdOutputFrameCompleted:
            m_totalFramesCompleted++;
            break;
        case bmdOutputFrameDropped:
            m_totalFramesDropped++;
            break;
        case bmdOutputFrameDisplayedLate:
            m_totalFramesCompleted++;
            break;
        default:
            break;
    }

    if (m_totalFramesCompleted % 100 == 0)
    {
        fprintf(stderr, "\rFrames: scheduled=%lu completed=%lu dropped=%lu   ",
                m_totalFramesScheduled, m_totalFramesCompleted, m_totalFramesDropped);
    }

    if (!scheduleNextFrame(false))
    {
        if (m_stopRequested)
            m_deckLinkOutput->StopScheduledPlayback(0, nullptr, 0);
    }

    return S_OK;
}

HRESULT DeckLinkOutput::ScheduledPlaybackHasStopped()
{
    m_running = false;
    m_stoppedCondition.notify_all();
    return S_OK;
}

HRESULT DeckLinkOutput::RenderAudioSamples(bool preroll)
{
    writeAudioSamples();

    if (preroll)
        m_deckLinkOutput->StartScheduledPlayback(0, m_frameTimescale, 1.0);

    return S_OK;
}

// --- IUnknown ---

HRESULT DeckLinkOutput::QueryInterface(REFIID /*iid*/, LPVOID* ppv)
{
    *ppv = nullptr;
    return E_NOINTERFACE;
}

ULONG DeckLinkOutput::AddRef()
{
    return ++m_refCount;
}

ULONG DeckLinkOutput::Release()
{
    ULONG newRef = --m_refCount;
    if (newRef == 0)
        delete this;
    return newRef;
}
