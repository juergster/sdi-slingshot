# SDI Slingshot

Simple CLI for Blackmagic DeckLink SDI playout from `.mov` / `.mp4` / `.mkv` files on Linux.

## Features

- DeckLink device enumeration (`--list-devices`)
- FFmpeg media probe (`--probe`)
- Scheduled SDI video playout (UYVY 8-bit)
- Audio playout (16-bit PCM, 48kHz, auto channel mapping)
- Colorspace-aware conversion (BT.709/BT.601, full/limited range detection)
- Automatic display mode matching (resolution + frame rate)
- Threaded decode pipeline for drop-free playback
- Loop mode (`--loop`)
- Clean Ctrl+C shutdown with playback stats
- Portable binary — statically linked FFmpeg, only standard system libs required

### Supported codecs

- **Video:** H.264, HEVC/H.265, Apple ProRes
- **Audio:** AAC, PCM (16/24/32-bit)
- **Containers:** MOV, MP4, MKV

## Usage

```bash
# List available DeckLink devices / SDI outputs
./sdi-slingshot --list-devices

# Probe a media file (resolution, fps, codec, audio, etc.)
./sdi-slingshot --probe input.mov

# Play out on device 0 (first SDI connector)
./sdi-slingshot --device 0 input.mov

# Loop playback continuously
./sdi-slingshot --device 0 --loop input.mp4

# Loop without audio
./sdi-slingshot --device 0 --loop --no-audio input.mp4
```

### Options

| Option | Description |
|---|---|
| `--list-devices` | List available DeckLink output devices |
| `--probe` | Probe media file and print info (no playout) |
| `--device N` | Use DeckLink device index N (default: 0) |
| `--loop` | Loop playback continuously until Ctrl+C |
| `--no-audio` | Disable audio playout |
| `--help` | Show usage information |

### Device numbering

Each DeckLink sub-device maps to a physical SDI BNC connector. For example,
a DeckLink 8K Pro with the default 4-sub-device profile shows:

```
[0] DeckLink 8K Pro (1)   ← BNC connector 1
[1] DeckLink 8K Pro (2)   ← BNC connector 2
[2] DeckLink 8K Pro (3)   ← BNC connector 3
[3] DeckLink 8K Pro (4)   ← BNC connector 4
```

The active profile (configurable via Blackmagic Desktop Video Setup) determines
how many sub-devices are available and how connectors are grouped.

## Architecture

```
┌─────────────┐    ┌──────────────┐    ┌─────────────────┐
│ MediaReader  │───>│ Decode Thread │───>│ Frame Queue (16) │
│ (FFmpeg)     │    │              │    └────────┬────────┘
│              │    │ Audio ──────>│──> Audio Buffer
└─────────────┘    └──────────────┘             │
                                                v
                                    ┌──────────────────────┐
                                    │   DeckLink Output     │
                                    │  (Callback Thread)    │
                                    │                      │
                                    │ ScheduleVideoFrame() │
                                    │ ScheduleAudioSamples()│
                                    └──────────────────────┘
```

- **MediaReader** — FFmpeg-based decoder. Opens the container, decodes video
  frames to UYVY with colorspace-correct conversion via `swscale`, decodes
  audio to interleaved 16-bit PCM at 48kHz via `swresample`.
- **Decode Thread** — Runs ahead of playback, maintaining a queue of 16
  pre-decoded frames. Audio samples are collected alongside video as packets
  are demuxed from the container.
- **DeckLink Output** — Implements `IDeckLinkVideoOutputCallback` and
  `IDeckLinkAudioOutputCallback`. The card's callback thread pops frames
  from the queue and schedules them. Audio is timestamped and scheduled
  at the 48kHz sample clock.

## Build

### Prerequisites

- **Blackmagic Desktop Video** drivers installed (provides `libDeckLinkAPI.so`)
- **g++** with C++17 support
- Standard dev packages: `zlib-devel`, `bzip2-devel`

### Building FFmpeg (one-time)

The project uses a minimal static FFmpeg build. From the project root:

```bash
mkdir -p third_party && cd third_party
curl -L -o ffmpeg-7.1.1.tar.xz https://ffmpeg.org/releases/ffmpeg-7.1.1.tar.xz
tar xf ffmpeg-7.1.1.tar.xz
cd ffmpeg-7.1.1
./configure \
  --prefix=$(pwd)/../ffmpeg-build \
  --enable-static --disable-shared \
  --disable-programs --disable-doc --disable-network \
  --disable-everything \
  --enable-demuxer=mov --enable-demuxer=matroska \
  --enable-decoder=h264 --enable-decoder=hevc --enable-decoder=prores \
  --enable-decoder=aac --enable-decoder=pcm_s16le \
  --enable-decoder=pcm_s24le --enable-decoder=pcm_s32le \
  --enable-parser=h264 --enable-parser=hevc --enable-parser=aac \
  --enable-protocol=file \
  --enable-swscale --enable-swresample \
  --disable-avdevice --disable-avfilter --disable-postproc \
  --disable-vaapi --disable-vdpau --disable-xlib --disable-libxcb --disable-libdrm \
  --enable-pic --enable-gpl
make -j$(nproc)
make install
```

### Building sdi-slingshot

```bash
make
```

## Distribution

The resulting binary (~19MB) only depends on standard Linux system libraries:
`libc`, `libstdc++`, `libm`, `libz`, `libbz2`, `libatomic`.

Copy it to any x86_64 Linux machine with Blackmagic Desktop Video drivers
installed and it will work. The DeckLink runtime (`libDeckLinkAPI.so`) is
loaded dynamically at runtime via `dlopen` — no link-time dependency.

## SDK

This project vendors the Linux DeckLink SDK v15.3 headers from
`Blackmagic_DeckLink_SDK_15.3/Linux/include/`. The vendored files include
`DeckLinkAPI.h`, `LinuxCOM.h`, and the `dlopen`-based `DeckLinkAPIDispatch.cpp`.
