#include "media_reader.h"

#import <AVFoundation/AVFoundation.h>

bool MediaReader::probeFile(const std::string& path, MediaInfo& outInfo, std::string& outError)
{
    @autoreleasepool
    {
        NSString* nsPath = [NSString stringWithUTF8String:path.c_str()];
        if (!nsPath)
        {
            outError = "Invalid path string";
            return false;
        }

        NSURL* url = [NSURL fileURLWithPath:nsPath];
        AVURLAsset* asset = [AVURLAsset URLAssetWithURL:url options:nil];
        if (!asset)
        {
            outError = "Unable to create AVURLAsset";
            return false;
        }

        NSArray<AVAssetTrack*>* videoTracks = [asset tracksWithMediaType:AVMediaTypeVideo];
        if ([videoTracks count] == 0)
        {
            outError = "No video track found in media file";
            return false;
        }

        AVAssetTrack* videoTrack = videoTracks[0];
        CGSize size = videoTrack.naturalSize;
        outInfo.width = (int)llround(fabs(size.width));
        outInfo.height = (int)llround(fabs(size.height));

        float nominalFps = videoTrack.nominalFrameRate;
        if (nominalFps > 0.0f)
            outInfo.fps = nominalFps;
        else
            outInfo.fps = 0.0;

        CMTime duration = asset.duration;
        outInfo.durationSeconds = CMTimeGetSeconds(duration);

        NSArray<AVAssetTrack*>* audioTracks = [asset tracksWithMediaType:AVMediaTypeAudio];
        outInfo.hasAudio = ([audioTracks count] > 0);

        CMFormatDescriptionRef formatDesc = (__bridge CMFormatDescriptionRef)[videoTrack.formatDescriptions firstObject];
        if (formatDesc)
        {
            FourCharCode codec = CMFormatDescriptionGetMediaSubType(formatDesc);
            char fourcc[5] = {0};
            fourcc[0] = (codec >> 24) & 0xFF;
            fourcc[1] = (codec >> 16) & 0xFF;
            fourcc[2] = (codec >> 8) & 0xFF;
            fourcc[3] = codec & 0xFF;
            outInfo.codec = fourcc;
        }
        else
        {
            outInfo.codec = "unknown";
        }

        return true;
    }
}
