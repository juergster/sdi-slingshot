#pragma once

#include <string>
#include <vector>

#include "DeckLinkAPI.h"
#include "DeckLinkAPIDiscovery.h"

struct DeckLinkDeviceInfo
{
    int index = -1;
    std::string name;
};

class DeckLinkOutput
{
public:
    static bool listDevices(std::vector<DeckLinkDeviceInfo>& outDevices, std::string& outError);

    // Simple mode recommendation helper. Actual playout mode matching happens during playback.
    static std::string recommendMode(int width, int height, double fps);
};
