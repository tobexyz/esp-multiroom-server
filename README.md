# esp-multiroom-server

A **Sendspin server** on an ESP32: it takes an audio stream from the **network** and sends it, in sync, to the Sendspin players of the network (for example [esp-speaker](https://github.com/tobexyz/esp-speaker),
YAACC on a phone, or any other player), and plays it on the speaker of the board too.

> **Status.** Under construction (branch `feat/group-role`; `main` is older). Built and tested on the computer (the pure parts, end to end from the input to a player: 276 tests, also with
> AddressSanitizer and UBSan, fuzz tests for everything that comes from the network) and built by CI. The owner's boards have run the network input (HTTP/HTTPS, MP3, FLAC, WAV, PCM, playlists),
> players, the speaker of the board and the controller endpoint. **New and not yet heard on a board:** AAC, stored stations and the station search, FLAC to the players, the visualizer role, the group
> manager role, pairing (token and static code), the DLNA renderer, resampling, metadata, per-player volume and delay. The libraries are pinned by commit until they are tagged after the board test;
> [docs/board-test.md](docs/board-test.md) is the checklist for it. The specification and the open tasks are in `.claude/specs/2026-12-18-network-input-server/`.

The firmware is built on three libraries: [esp-sendspin-core](https://github.com/tobexyz/esp-sendspin-core) (the protocol), [esp-device-kit](https://github.com/tobexyz/esp-device-kit) (Wi-Fi and portal,
web server, store, audio output: nothing of Sendspin) and [esp-sendspin-device](https://github.com/tobexyz/esp-sendspin-device) (the identity and the player sink of a Sendspin device). Sister projects:
[esp-speaker](https://github.com/tobexyz/esp-speaker) (a player) and [esp-musicvisualizer](https://github.com/tobexyz/esp-musicvisualizer) (a visualizer). The interfaces are in [docs/api.md](docs/api.md).

## What it does

* **Input** (*Stream* tab): an http:// or https:// address of an MP3 or AAC stream (internet radio), a FLAC, WAV or raw PCM stream, or a playlist (.m3u, .pls) that names one. Other sample rates are converted to
  44.1 or 48 kHz, mono is played on both channels. If the connection breaks the input connects again by itself. **Play again after a restart** (off by default) starts the address by itself once
  the device is on your network. **AAC** (ADTS, what stations send as `audio/aac` and `audio/aacp`) is decoded with FAAD2: AAC LC, and HE-AAC with SBR in its low power form; HE-AAC v2 (parametric stereo, often 24 to 32 kbit/s) plays in mono,
  5.1 is mixed down to stereo. Not supported: LATM/LOAS and MP4 files, more than 6 channels, HLS (AAC in transport-stream segments) and Ogg/Opus. **Not tried on a board:** the decoder keeps about 25 KB of its working
  data on the stack (a task of 36 KB that exists only while an AAC stream plays, so that the input task keeps its 24 KB; the first frame of a stream logs how much of the stack was never used) and about 60 KB of the heap for stereo LC (measured on the computer with 64 bit pointers; SBR adds more; the blocks above 4 KB go to the PSRAM by the default rule of the board's malloc); the CPU cost is not measured.
* **Players**: it dials the Sendspin players it finds on the network (mDNS `_sendspin._tcp`) that you tick. A player that is not reachable is tried again after 2, 4, 8 and then every 16 seconds, at once
  when it shows up at another address. Players that dial the server themselves are not accepted yet.
* **Players added by a controller** (role `_yaacc_group@v1`, specified in [yaacc-roles-for-sendspin](https://github.com/tobexyz/yaacc-roles-for-sendspin)): a controller that offers the role is told the
  players (those that are connected are the group, the others are pending, with the reason if they failed) and may add a player by its address or let one go. The server runs one group of at most 8
  players, so it offers `add_player` and `remove_player` only. An added player is stored like a ticked one (with its address) and is dialled the same way. A name is resolved with the DNS of your
  network.
* **Stations** (*Stream* tab): radio stations that you use, up to 20, each a name and an http:// or https:// address of a stream (a playlist address works as well). *Play* sets the address and starts it;
  *Save the address above as a station* adds the address of the Input card under the name that you type (an address that is saved already is renamed). The stations are in the flash under keys of their
  own (a name of up to 48 characters, an address of up to 300), a factory reset erases them.
  **Search stations** asks the open directory [radio-browser.info](https://www.radio-browser.info) for a name and lists what it knows (name, codec, bitrate, country; *MP3 only* is on by default, MP3 is what
  the device plays); *Play* and *Save* work as for the saved ones. The search runs **in the browser of the page, not on the device**: the device makes no connection for it and spends no memory on it, and the
  directory sees the address of the browser, not that of the device. The browser needs internet for it.
* **Buffer at the players** (*Stream* tab, 200 to 3000 ms, default 1500, applies after a restart): the audio goes out that long before it plays and the first sound begins that long after the
  start. A stall of the Wi-Fi that is shorter than the buffer is not heard; a longer buffer helps a speaker that stutters (its Status tab shows *underruns*), at the price of a later start.
  Uncompressed 44.1 kHz stereo is 1.4 Mbit/s on the air for each player.
* **FLAC to the players** (*Stream* tab, on by default, applies from the next start of a stream): a player that offers the stream format as FLAC (the speaker does) gets FLAC, which is about half of
  the bytes of PCM for music and almost nothing for silence; the samples are the same (FLAC is lossless). The chunks are encoded on the task of the link of each player (about 10 KB of memory for
  each), the queue keeps PCM. The order of the player's own list decides (a player that lists PCM first, as the YAACC phone does, gets PCM). A player that does not offer FLAC, or the switch off, gets PCM. The Status of a player on the Stream tab says which one it is (*streaming FLAC*).
* **Visualizer role** (`visualizer@v1`): a display that lists the role (the music visualizer on an LED strip, the YAACC phone as a display) and is ticked in the list gets the analysis of the
  audio of the group: loudness (K-weighted, BS.1770), the dominant frequency (A-weighted), the spectrum in the bins that the display asked for (mel, log or linear), and the onsets
  (`peak`). The stream starts when the display has said what it wants, is available and the group plays, follows a change of its request in place, and ends when the group stops;
  the frames go out in the order of their times and never exceed the buffer that the display announced. The analysis (single precision, about 50 KB of PSRAM) runs only while a
  display wants frames, on a task of its own with a low priority (a busy device gives the displays fewer frames, the audio is not delayed; the log says `viz: the analysis is behind`). The switch *Visualizer for displays* (Stream tab) turns the whole thing off. `beat` is not made (there is no tempo tracker). A device with both roles gets the stream and the frames. The Status of a display on the Stream tab says
  *visualizer, N frames*.
* **Volume and delay of each player** (*Stream* tab): the volume and mute of one player, and an output delay (0-5000 ms) that is stored per player and sent again after each connection; without a value
  the player keeps its own delay. The group volume of a controller moves all players by the algorithm of the specification.
* **Controllers** (YAACC, Music Assistant style clients): play, stop, volume and mute of the group; a controller that also shows what plays (YAACC does) is told the title and artist of the stream (a
  station's "Artist - Title" is split), the station as the album, and the position.
* **The speaker of the board** is a member of the group (*Audio* tab), with its own output, volume and delay.

## Pairing and approval

All connections are encrypted. Without pairing, nobody proves who the other side is, so the server only plays to a client that you approved (or paired) and only lets a controller in that you approved (or paired).

* **Players** (found on the network, ticked on the *Stream* tab): the first device that connects under a ticked name is approved and remembered as that player; another device under the
  same name is held at *waits for your approval* on the *Pairing* tab.
* **Controllers** (YAACC and others that dial this server): held until you approve them or pair them. YAACC does not take unpaired servers by default, so it waits at *needs pairing*.
* **Pairing** with the Pairing PSK method: copy the **token** of the device (`SP:0...`: web page of esp-speaker or esp-musicvisualizer, System tab, Pairing card; YAACC: its Sendspin settings)
  and paste it into *Pairing > Pair with a token*. A connected client pairs at once, others when they connect. Both sides then keep a shared secret (a long-term PSK); the *Pairing* tab lists the
  pairings and unpairs. A client that lost its pairing is held at *has lost its pairing* and can be paired again with its token.
* **Pairing with the static code** (a device that shows an 8-digit code on its web page: esp-speaker, esp-musicvisualizer): *Pairing > Pair with a code*: choose the connected device, press **Start**,
  hold the **BOOT button of the device for two seconds** (it opens its pairing window for five minutes; the page says when the device is ready) and type the code. Both sides prove that they know
  the code (CPace) without sending it, then agree on the long-term PSK. A wrong code pairs nothing; the device allows five wrong tries per window. Only type a code you read on the page of the device itself.
  The dynamic code (the device tells you a new code each time) is not implemented yet.

The pairings, approvals and the remembered players are in the flash (up to 16 pairings); the tokens you paste are kept in RAM until the pairing happens. A factory reset erases all of it.

## DLNA / UPnP renderer

The server announces itself as a **MediaRenderer** (SSDP, port 1900; control and description on port 80 of the web server). A control point (YAACC: *Play on...*, BubbleUPnP, Kodi, VLC,
Windows "Cast to device") that picks it plays a track on the whole group, through the same input as the address on the *Stream* tab.

* Actions: SetAVTransportURI, Play, Pause, Stop, the Get... actions of the three services, volume and mute (the **group** volume and mute, the same as a Sendspin controller sets). Seek, Next and
  Previous answer with the UPnP "not available" errors; the control point sends the tracks one by one. When a track ends the transport returns to STOPPED, so the control point goes on.
* Formats: MP3, **FLAC** (8 to 24 bit, mono or stereo), WAV and raw PCM (`audio/L16` is big endian as the standard says), http and https; the title comes from the metadata of the control point. Any sample rate is converted to 44.1 or 48 kHz (a polyphase filter, 90 dB stop band; 22.05, 88.2 and 176.4 kHz go to 44.1, 8, 16, 32, 64, 96 and 192 kHz to 48) and any depth to 16 bit; mono is played on both channels. More than two channels are refused with the reason.
* Pause stops reading and ends the stream at once; Play goes on where the reading stopped (up to a second of audio in the buffer is skipped). A server that closed the connection meanwhile makes
  Play start the track again.
* **UPnP has no password**: while the switch *DLNA renderer* (Device card, System tab, on by default) is on, anyone on the network can play an address on the group. Switch it off if that is not what you want.
* The *Status* tab shows the transport, the track and the number of subscribers. Not built: gapless playback (SetNextAVTransportURI), seeking, playlists on the device, HLS, Ogg and Opus.

## Security notes

* The web page has **no password** until you set one (System tab); the *Status* tab says so as long as there is none. Everyone on the network can then change the settings and play.
* The DLNA renderer has no password in any case; the switch is on by default.
* The connections to controllers and players are encrypted; who is on the other end is only known after pairing (see above).

## First test on a board

Nothing of the latest work (FLAC, the visualizer role, the takeover rules) has run on a board yet: see [docs/board-test.md](docs/board-test.md) for what to flash, what to expect and what to write down.

## Tests

`cmake -S . -B build && cmake --build build && ctest --test-dir build`: the pure parts (input, resampler, engine, feed, the whole chain from the ring to a client session, settings, metadata, backoff,
UPnP, pairing book). The code that needs the Arduino core is built by CI only.


Fuzz tests (`test/test_fuzz.cpp`: the HTTP, ICY, WAV, MP3, FLAC, playlist, SOAP, SSDP and DIDL parsers, the settings patches and the group commands) run with the normal tests on seeded rounds. For a long run with the sanitizers:

```
cmake -S . -B build-san -DCMAKE_BUILD_TYPE=RelWithDebInfo -DSANITIZE=ON && cmake --build build-san --target unit_tests
FUZZ_ROUNDS=50 ./build-san/unit_tests fuzz_
```

A failure prints its seed; the CI job "Tests with sanitizers and fuzzing" runs the suite in that build.
## Build

The MP3 decoder is a git submodule: `git clone --recurse-submodules https://github.com/tobexyz/esp-multiroom-server` (or `git submodule update --init` in an existing clone).
Then `pio run` builds the firmware and `cmake -S . -B build && cmake --build build && ctest --test-dir build` the tests on the computer.

## License

GNU General Public License version 3 (see `LICENSE`).

## Trademarks

Sendspin is a trademark of the Open Home Foundation. This project is independent: it is not affiliated with, endorsed by or certified by the Open Home Foundation. It implements the open
Sendspin protocol and names it to say what it is compatible with (see the [trademark policy](https://github.com/Sendspin/spec/blob/main/TRADEMARKS.md)).
