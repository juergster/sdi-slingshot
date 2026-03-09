#include <iostream>
#include <string>
#include <vector>

#include "DeckLinkAPI.h"
#include "DeckLinkAPIDiscovery.h"

static void printUsage()
{
    std::cout << "sdi-slingshot [--list-devices] [--device N] [--loop] [--no-audio] <file.mov|file.mp4>\n";
}

static bool listDevices()
{
    IDeckLinkIterator* iterator = CreateDeckLinkIteratorInstance();
    if (!iterator)
    {
        std::cerr << "DeckLink: unable to create iterator. Is Desktop Video installed?\n";
        return false;
    }

    IDeckLink* deckLink = nullptr;
    int idx = 0;
    std::cout << "Available DeckLink output devices:\n";
    while (iterator->Next(&deckLink) == S_OK)
    {
        CFStringRef nameRef = nullptr;
        if (deckLink->GetDisplayName(&nameRef) == S_OK && nameRef)
        {
            char nameBuf[512] = {0};
            if (CFStringGetCString(nameRef, nameBuf, sizeof(nameBuf), kCFStringEncodingUTF8))
                std::cout << "  [" << idx << "] " << nameBuf << "\n";
            else
                std::cout << "  [" << idx << "] (unreadable name)\n";
            CFRelease(nameRef);
        }
        else
        {
            std::cout << "  [" << idx << "] (unknown)\n";
        }

        deckLink->Release();
        idx++;
    }

    iterator->Release();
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
    int deviceIndex = 0;
    bool loop = false;
    bool audio = true;
    std::string inputFile;

    for (int i = 1; i < argc; ++i)
    {
        std::string arg = argv[i];
        if (arg == "--list-devices")
            listOnly = true;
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

    std::cout << "Current status:\n";
    std::cout << "  - DeckLink SDK wired\n";
    std::cout << "  - Device listing implemented\n";
    std::cout << "  - Playback pipeline scaffolded\n";
    std::cout << "\nNext: AVFoundation decode + scheduled SDI output.\n";

    return 0;
}
