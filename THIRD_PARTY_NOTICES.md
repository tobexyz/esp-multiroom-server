# Third party notices

esp-multiroom-server is licensed under the GNU General Public License version 3 (see `LICENSE`). It contains or uses the following.

## minimp3

`lib/server_core/src/minimp3/minimp3.h`: the MP3 decoder, by lieff and contributors, <https://github.com/lieff/minimp3>. Public domain: CC0 1.0 Universal, the licence text is
in `lib/server_core/src/minimp3/LICENSE`. The file is the one of the master branch as fetched on 2026-12-19 (SHA-256
`4cad6217a2aacbe0a0b3daef92832dc8b3c9157fead653b22d8e725708fb49a1`); it is not changed.

## Libraries that PlatformIO fetches at build time (not part of this repository)

- esp-sendspin-core and esp-device-kit (the same author, GPL-3.0-or-later).
- The Arduino core for the ESP32 and the ESP-IDF (LGPL-2.1 and Apache-2.0, as their projects state).
- TLV320DAC3101 (yellobyte) and the Adafruit libraries named in `platformio.ini`, each under its own licence.

## Trademarks

Sendspin is a trademark of the Open Home Foundation. This project is independent: it is not affiliated with, endorsed by or certified by the Open Home Foundation.
