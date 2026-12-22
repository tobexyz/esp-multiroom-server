# Third party notices

esp-multiroom-server is licensed under the GNU General Public License version 3 (see `LICENSE`). It contains or uses the following.

## minimp3

The MP3 decoder, by lieff and contributors, <https://github.com/lieff/minimp3>, a git submodule in `third_party/minimp3` at the commit
`1e6bba12c4e0a9dbe6f6df3f2b63948afd408a13` ("Zero dec in mp3dec_ex_open/mp3dec_ex_open_w before opening file", the head of its master branch on 2026-12-19). Only its header
`minimp3.h` is used (the include path is set in `CMakeLists.txt` and `platformio.ini`); nothing of it is copied or changed. Public domain: CC0 1.0 Universal, the licence text is
in `third_party/minimp3/LICENSE`. Clone this repository with `git clone --recurse-submodules`, or run `git submodule update --init` afterwards.

## FAAD2

The AAC decoder, <https://github.com/knik0/faad2> ("Freeware Advanced Audio (AAC) Decoder including SBR decoding"), a git submodule in `third_party/faad2` at the commit
`a335040022e14ff9b6c54bbd459590d4c7edffe8` (version 2.11.4 of its `properties.json`). Only `libfaad` and `include` are used; nothing of it is copied or changed. Licence: GNU General Public
License version 2 **or (at your option) any later version** (the header of every source file; the text is in `third_party/faad2/COPYING`), so it is used here under the GPL version 3 like the
rest. Its sources say "Code from FAAD2 is copyright (c) Nero AG, www.nero.com" and that the decoder is for free software only; that notice stays in the sources and is repeated here. It is built
by `CMakeLists.txt` (the tests) and `tools/faad2_build.py` (the firmware) as AAC LC with HE-AAC (SBR in its low power form, without parametric stereo); without the MAIN, LTP, SSR, LD and DRM
profiles. Note: a patent licence for AAC (Via Licensing) may be needed to *distribute* a product that decodes AAC in some countries; this repository gives source code only and no advice on that.
Clone with `git clone --recurse-submodules`, or run `git submodule update --init` afterwards.

## Libraries that PlatformIO fetches at build time (not part of this repository)

- esp-sendspin-core and esp-device-kit (the same author, GPL-3.0-or-later).
- The Arduino core for the ESP32 and the ESP-IDF (LGPL-2.1 and Apache-2.0, as their projects state).
- TLV320DAC3101 (yellobyte) and the Adafruit libraries named in `platformio.ini`, each under its own licence.

## Trademarks

Sendspin is a trademark of the Open Home Foundation. This project is independent: it is not affiliated with, endorsed by or certified by the Open Home Foundation.
