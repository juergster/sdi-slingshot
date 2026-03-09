# SDI Slingshot

Simple CLI for Blackmagic DeckLink SDI playout from `.mov` / `.mp4` files.

## Status
Initial implementation scaffold.

Implemented:
- CLI argument parsing
- DeckLink device enumeration (`--list-devices`)
- AVFoundation media probe (`--probe`) for `.mov` / `.mp4`
- Build system + SDK wiring

Planned next:
- Frame decode path
- DeckLink scheduled frame output
- Optional SDI audio playout

## Build

```bash
cd /Users/admin/Tools/sdi-slingshot
make
```

## Usage

```bash
./sdi-slingshot --list-devices
./sdi-slingshot --probe input.mov
./sdi-slingshot --device 0 input.mov
./sdi-slingshot --device 0 --loop --no-audio input.mp4
```

## SDK

This project uses files from:
`/Users/admin/Tools/Blackmagic_decklink_SDK`

Copied into `sdk/include/`:
- `DeckLinkAPI.h`
- `DeckLinkAPIDiscovery.h`
- `DeckLinkAPIModes.h`
- `DeckLinkAPITypes.h`
- `DeckLinkAPIDispatch.cpp`

## Notes

You must have Blackmagic Desktop Video drivers installed for DeckLink device discovery/output.
