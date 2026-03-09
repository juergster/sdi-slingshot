#include "decklink_output.h"

#include <CoreFoundation/CoreFoundation.h>

bool DeckLinkOutput::listDevices(std::vector<DeckLinkDeviceInfo>& outDevices, std::string& outError)
{
    IDeckLinkIterator* iterator = CreateDeckLinkIteratorInstance();
    if (!iterator)
    {
        outError = "DeckLink iterator unavailable (Desktop Video runtime likely missing)";
        return false;
    }

    IDeckLink* deckLink = nullptr;
    int idx = 0;
    while (iterator->Next(&deckLink) == S_OK)
    {
        DeckLinkDeviceInfo info;
        info.index = idx;

        CFStringRef nameRef = nullptr;
        if (deckLink->GetDisplayName(&nameRef) == S_OK && nameRef)
        {
            char nameBuf[512] = {0};
            if (CFStringGetCString(nameRef, nameBuf, sizeof(nameBuf), kCFStringEncodingUTF8))
                info.name = nameBuf;
            else
                info.name = "(unreadable name)";
            CFRelease(nameRef);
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
    // Human-readable helper only. Real implementation should query supported IDeckLinkDisplayMode.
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
