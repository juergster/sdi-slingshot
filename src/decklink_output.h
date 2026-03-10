#pragma once

#include <string>
#include <vector>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <deque>
#include <thread>
#include <cstdint>

#include "DeckLinkAPI.h"
#include "DeckLinkAPIDiscovery.h"
#include "media_reader.h"

struct DeckLinkDeviceInfo
{
    int index = -1;
    std::string name;
};

struct PlaybackConfig
{
    int deviceIndex = 0;
    bool loop = false;
    bool audio = true;
};

class DeckLinkOutput : public IDeckLinkVideoOutputCallback, public IDeckLinkAudioOutputCallback
{
public:
    DeckLinkOutput();
    ~DeckLinkOutput();

    static bool listDevices(std::vector<DeckLinkDeviceInfo>& outDevices, std::string& outError);
    static std::string recommendMode(int width, int height, double fps);

    bool init(const PlaybackConfig& config, MediaReader& reader, std::string& outError);
    bool run(std::string& outError);
    void requestStop();
    void waitUntilStopped();

    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, LPVOID* ppv) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    // IDeckLinkVideoOutputCallback
    HRESULT STDMETHODCALLTYPE ScheduledFrameCompleted(IDeckLinkVideoFrame* completedFrame, BMDOutputFrameCompletionResult result) override;
    HRESULT STDMETHODCALLTYPE ScheduledPlaybackHasStopped() override;

    // IDeckLinkAudioOutputCallback
    HRESULT STDMETHODCALLTYPE RenderAudioSamples(bool preroll) override;

private:
    bool findDisplayMode(std::string& outError);
    bool scheduleNextFrame(bool prerolling);
    void writeAudioSamples();
    void decodeThreadFunc();

    std::atomic<int32_t> m_refCount{1};

    IDeckLink* m_deckLink = nullptr;
    IDeckLinkOutput* m_deckLinkOutput = nullptr;
    IDeckLinkDisplayMode* m_displayMode = nullptr;

    MediaReader* m_reader = nullptr;
    PlaybackConfig m_config;

    BMDTimeValue m_frameDuration = 0;
    BMDTimeScale m_frameTimescale = 0;
    unsigned long m_framesPerSecond = 0;

    unsigned long m_totalFramesScheduled = 0;
    unsigned long m_totalFramesCompleted = 0;
    unsigned long m_totalFramesDropped = 0;

    static constexpr int kPrerollFrames = 8;
    static constexpr unsigned int kAudioWaterLevel = 48000;

    std::mutex m_mutex;
    std::condition_variable m_stoppedCondition;
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_stopRequested{false};

    // Decode thread and frame queue
    std::thread m_decodeThread;
    std::mutex m_frameMutex;
    std::condition_variable m_frameAvailable;
    std::condition_variable m_frameConsumed;
    std::deque<VideoFrame> m_frameQueue;
    std::atomic<bool> m_decoderDone{false};
    static constexpr size_t kMaxQueuedFrames = 16;

    // Audio buffer
    std::mutex m_audioMutex;
    std::vector<int16_t> m_audioBuffer;
    size_t m_audioBufferReadPos = 0;
    uint64_t m_audioSamplesWritten = 0;
};
