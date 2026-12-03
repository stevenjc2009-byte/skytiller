# Skytiller

A 2D rocket building and space flight game for the Nintendo 3DS. Build rockets from parts,
fly them to orbit, and land on planets and moons.

![Rocket](docs/art/preview_rocket.png)

## Download

Get the newest `skytiller.cia` from [Releases](https://github.com/stevenjc2009-byte/skytiller/releases/latest).
Install it with FBI, or scan the QR code on the release page with FBI. Needs a homebrew-enabled 3DS.

The game looks for newer versions by itself: main menu, UPDATE. Your saves stay.

## Build

Needs devkitARM with libctru, citro2d and citro3d, plus bannertool and makerom,
and the 3ds-curl, 3ds-mbedtls and 3ds-zlib portlibs.

    py -3 tools/gen_art.py     # draws the sprites
    sh tools/build.sh          # build-out/skytiller.cia and .3dsx
    sh tools/test.sh           # tests that run on the PC
