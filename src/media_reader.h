#pragma once

#include <string>

struct MediaInfo
{
    int width = 0;
    int height = 0;
    double fps = 0.0;
    double durationSeconds = 0.0;
    bool hasAudio = false;
    std::string codec;
};

class MediaReader
{
public:
    static bool probeFile(const std::string& path, MediaInfo& outInfo, std::string& outError);
};
