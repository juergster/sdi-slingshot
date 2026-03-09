#include <iostream>
#include <string>
#include <vector>

#include "decklink_output.h"
#include "media_reader.h"

static void printUsage()
{
    std::cout << "sdi-slingshot [--list-devices] [--probe] [--device N] [--loop] [--no-audio] <file.mov|file.mp4>\n";
}

static bool listDevices()
{
    std::vector<DeckLinkDeviceInfo> devices;
    std::string err;
    if (!DeckLinkOutput::listDevices(devices, err))
    {
        std::cerr << "DeckLink: " << err << "\n";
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
        else if (!arg.empty() && arg[0] != '-')
            inputFile = arg;
        else
        {
            printUsage();
            return 1;
        }
    }

    if (listOnly)
        return listDevices() ? 0 : 1;

    if (inputFile.empty())
    {
        printUsage();
        return 1;
    }

    std::cout << "SDI Slingshot (initial implementation)\n";
    std::cout << "Input: " << inputFile << "\n";
    std::cout << "Device index: " << deviceIndex << "\n";
    std::cout << "Loop: " << (loop ? "yes" : "no") << "\n";
    std::cout << "Audio: " << (audio ? "yes" : "no") << "\n\n";

    MediaInfo info;
    std::string probeErr;
    if (!MediaReader::probeFile(inputFile, info, probeErr))
    {
        std::cerr << "Media probe failed: " << probeErr << "\n";
        return 1;
    }

    std::cout << "Media info:\n";
    std::cout << "  Resolution: " << info.width << "x" << info.height << "\n";
    std::cout << "  FPS: " << info.fps << "\n";
    std::cout << "  Duration: " << info.durationSeconds << "s\n";
    std::cout << "  Codec: " << info.codec << "\n";
    std::cout << "  Has audio: " << (info.hasAudio ? "yes" : "no") << "\n";
    std::cout << "  Suggested DeckLink mode: " << DeckLinkOutput::recommendMode(info.width, info.height, info.fps) << "\n\n";

    if (probeOnly)
    {
        std::cout << "Probe complete (--probe mode, no SDI playout attempted).\n";
        return 0;
    }

    std::cout << "Current status:\n";
    std::cout << "  - DeckLink SDK wired\n";
    std::cout << "  - Device listing implemented\n";
    std::cout << "  - AVFoundation file probe implemented\n";
    std::cout << "  - Scheduled SDI playout implementation pending\n";

    std::cout << "\nNext: decode frames + schedule to IDeckLinkOutput.\n";
    return 0;
}
