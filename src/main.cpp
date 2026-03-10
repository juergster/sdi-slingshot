#include <iostream>
#include <string>
#include <vector>
#include <csignal>
#include <atomic>

#include "decklink_output.h"
#include "media_reader.h"

static std::atomic<bool> g_signalReceived{false};
static DeckLinkOutput* g_outputPtr = nullptr;

static void signalHandler(int /*sig*/)
{
    g_signalReceived = true;
    if (g_outputPtr)
        g_outputPtr->requestStop();
}

static void printUsage()
{
    std::cerr << "Usage: sdi-slingshot [OPTIONS] <file.mov|file.mp4>\n"
              << "\n"
              << "Options:\n"
              << "  --list-devices   List available DeckLink output devices\n"
              << "  --probe          Probe media file and print info (no playout)\n"
              << "  --device N       Use DeckLink device index N (default: 0)\n"
              << "  --loop           Loop playback continuously\n"
              << "  --no-audio       Disable audio playout\n"
              << "\n"
              << "Examples:\n"
              << "  sdi-slingshot --list-devices\n"
              << "  sdi-slingshot --probe input.mov\n"
              << "  sdi-slingshot --device 0 input.mov\n"
              << "  sdi-slingshot --device 0 --loop --no-audio input.mp4\n";
}

static bool doListDevices()
{
    std::vector<DeckLinkDeviceInfo> devices;
    std::string err;
    if (!DeckLinkOutput::listDevices(devices, err))
    {
        std::cerr << "Error: " << err << "\n";
        return false;
    }

    std::cout << "Available DeckLink output devices:\n";
    for (const auto& d : devices)
        std::cout << "  [" << d.index << "] " << d.name << "\n";

    if (devices.empty())
        std::cout << "  (none found)\n";

    return true;
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        printUsage();
        return 1;
    }

    bool listOnly = false;
    bool probeOnly = false;
    int deviceIndex = 0;
    bool loop = false;
    bool audio = true;
    std::string inputFile;

    for (int i = 1; i < argc; ++i)
    {
        std::string arg = argv[i];
        if (arg == "--list-devices")
            listOnly = true;
        else if (arg == "--probe")
            probeOnly = true;
        else if (arg == "--loop")
            loop = true;
        else if (arg == "--no-audio")
            audio = false;
        else if (arg == "--device" && i + 1 < argc)
            deviceIndex = std::stoi(argv[++i]);
        else if (arg == "--help" || arg == "-h")
        {
            printUsage();
            return 0;
        }
        else if (!arg.empty() && arg[0] != '-')
            inputFile = arg;
        else
        {
            std::cerr << "Unknown option: " << arg << "\n";
            printUsage();
            return 1;
        }
    }

    if (listOnly)
        return doListDevices() ? 0 : 1;

    if (inputFile.empty())
    {
        std::cerr << "Error: No input file specified.\n";
        printUsage();
        return 1;
    }

    // Open and probe media file
    MediaReader reader;
    std::string err;
    if (!reader.open(inputFile, err))
    {
        std::cerr << "Error: " << err << "\n";
        return 1;
    }

    const MediaInfo& info = reader.info();

    std::cout << "Input: " << inputFile << "\n"
              << "  Resolution: " << info.width << "x" << info.height << "\n"
              << "  FPS: " << info.fps << "\n"
              << "  Duration: " << info.durationSeconds << "s\n"
              << "  Codec: " << info.codec << "\n"
              << "  Audio: " << (info.hasAudio ? "yes" : "no");
    if (info.hasAudio)
        std::cout << " (" << info.audioChannels << "ch, " << info.audioSampleRate << " Hz)";
    std::cout << "\n"
              << "  Suggested mode: " << DeckLinkOutput::recommendMode(info.width, info.height, info.fps) << "\n\n";

    if (probeOnly)
    {
        std::cout << "Probe complete.\n";
        return 0;
    }

    // Set up signal handlers
    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);

    // Initialize DeckLink output
    DeckLinkOutput output;
    g_outputPtr = &output;

    PlaybackConfig config;
    config.deviceIndex = deviceIndex;
    config.loop = loop;
    config.audio = audio;

    if (!output.init(config, reader, err))
    {
        std::cerr << "Error: " << err << "\n";
        return 1;
    }

    std::cout << "Starting SDI playout"
              << (loop ? " (loop)" : "")
              << (!audio ? " (no audio)" : "")
              << "...\n"
              << "Press Ctrl+C to stop.\n\n";

    if (!output.run(err))
    {
        std::cerr << "Error: " << err << "\n";
        return 1;
    }

    // Block until playback finishes (end of file) or Ctrl+C
    output.waitUntilStopped();
    g_outputPtr = nullptr;
    reader.close();

    std::cout << "Playback finished.\n";
    return 0;
}
