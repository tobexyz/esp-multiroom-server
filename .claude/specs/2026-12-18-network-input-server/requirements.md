# Requirements: a Sendspin server on an ESP32, the audio comes from the network

Status: spec for the owner to confirm; nothing built. Written 2026-12-18.

## Idea (owner, 2026-12-18)

After the visualizer and the speaker, an ESP32 that is a Sendspin **server**: it gets an audio stream and pushes it to the Sendspin receivers of the network. The first input is the **network**
(later inputs: line-in through an I2S ADC, perhaps Bluetooth through a module; see `decisions.md`).

## Goals

- **G1. One network input.** The device plays an **audio stream from a URL** (HTTP; Icecast / Shoutcast internet radio, or a plain audio stream or file) to the players of **one group**.
  Formats of the first version: raw PCM / WAV, FLAC (the FLAC decoder exists in `esp-sendspin-core`) and **MP3** (decision D2: minimp3, vendored).
- **G2. Players found and connected by the server.** The server finds players by mDNS (`_sendspin._tcp`) and connects to them (server-initiated mode, the mode the protocol recommends), the way
  YAACC's hub does. It handles the encrypted connection (Noise `KKpsk2`, server = initiator) with the **unpaired** mode first and pairing (the pairing token of a player) after that.
- **G3. In sync.** All players of the group play the same stream in sync, on the timeline of the server's clock (the clock replies, timestamps on every chunk, a lead that fits the buffer of the slowest player).
- **G4. Control.**
  - The **Sendspin controller role** on the server's own endpoint (`supported_commands`, `client/command`, `group/update`): play, pause/stop, volume, mute from any controller client (YAACC's controller card, Music Assistant's style of clients).
  - A **web UI and a small JSON API** (same look, captive portal, Wi-Fi setup, password and firmware update as `esp-speaker`) for what the protocol has no place for: the URL, which players are in the group, per-player volume and delay, pairing, status, log.
- **G5. Found by others.** The server announces `_sendspin-server._tcp` (and the web UI by the mDNS name `esp-multiroom-server.local`), so YAACC lists it as a Sendspin server with its controller card.
- **G6. Metadata.** The title of the stream (Icecast `StreamTitle`) goes to the players that have the metadata role.
- **G8. A speaker of its own (owner, 2026-12-18).** The board has the DAC of the YB-ESP32-S3-DAC, so the server can also **play the stream itself** as one more member of the group (the local output can be switched on and off in the UI). One board can then be tried alone, and the
  server is a speaker with the server in it. Because the timeline is the server's own clock, the local member needs no clock synchronisation: it plays chunk *n* at `t0 + n*20 ms` plus its output delay.
- **G7. Robust.** The input reconnects after an error (back off), a player that goes and comes back rejoins the running stream, the Wi-Fi roams between APs of the same SSID like the speaker.

## Non-goals (version 1)

- **The Yamaha Extended Control API (YXC) as a control plane**, any other proprietary remote-control API, and anything that identifies the device as a product of another company (decision D3).
- Other inputs: line-in, Bluetooth, AirPlay, Spotify Connect, DLNA renderer, local files, SD card (later, each its own spec).
- More than one group, a queue or playlists, searching a library.
- AAC / HE-AAC / Opus / Vorbis streams, resampling, mixing (the local member and the players play the stream's own rate). A stream whose rate no player accepts is refused with a message.
- Encoding FLAC to the players (PCM only at first; decision D4).
- HTTPS streams with certificate checking (plain HTTP first; decision D6).
- Video, artwork, the visualizer feed (roles of the protocol that other servers do; later).

## Hardware

The ESP32-S3 with PSRAM (the same module class as `esp-speaker`: N16R8, 8 MB octal PSRAM). The server needs PSRAM for the buffer of the input and the queues of the players. The board has the audio output of `esp-speaker` (the DAC TLV320DAC3101) for the local member of the group (G8); without that board the server works without a local output.

## Acceptance criteria

- **A1.** A WAV/PCM stream, a FLAC stream and an MP3 stream at 44.1 and at 48 kHz (16 bit, stereo) from a URL play on two `esp-speaker` boards, audibly in sync (the measured offset between the boards is recorded; the target is the one of the speakers' own sync controller).
- **A2.** The number of players that run without drop-outs is **measured** and written down (the estimate is 4 to 6 with PCM, see `design.md`); with more players than the device can serve the surplus ones are refused with a message, the others are not disturbed.
- **A3.** A drop of the input (server closes, Wi-Fi gone) does not end the session: the server reconnects, the players get a `stream/clear`, then the stream again; the web UI shows the state.
- **A4.** A player that is switched off and on again, or that roams to another AP, rejoins by itself within a few seconds.
- **A5b.** With the local output on, the board plays the stream itself, in sync with the other members (the offset to an `esp-speaker` is recorded), and with the local output off it plays nothing.
- **A5.** From YAACC's controller card: play, pause and volume work; the title of the stream is shown on a player that lists the metadata role.
- **A6.** Everything of the protocol that is pure (the server session, the timeline, the pacer, the queues, the ICY parser, the WAV header, the settings) is tested on the computer, as in the sister projects; the firmware builds in CI.
