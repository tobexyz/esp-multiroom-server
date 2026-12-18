# Tasks: the Sendspin server on an ESP32

Rules: tests first; the pure parts are tested on the computer; the firmware builds in CI (PlatformIO packages are not reachable from the assistant's sandbox, so only CI builds firmware); feature branches; no pull request unless asked.

## Group 0: spikes (answer the "verify" points before the design is fixed)

- [ ] S1. **Network capacity.** On the board: N parallel TCP connections to N test sockets (or to N `esp-speaker`s), 1.41 Mbit/s each in 20 ms chunks, plus an input stream; find the number of connections without a late chunk. Record the numbers.
- [ ] S2. **Input and memory.** HTTP fetch of a WAV, a FLAC and an Icecast stream (ICY) into a PSRAM ring; decode the FLAC; check the free internal RAM and PSRAM with 6 player links.
- [ ] S3. **Noise initiator against the speaker.** A host test of the initiator against the existing `NoiseResponder` and the `noiseprotocol` script, then against a real `esp-speaker` (unpaired).

## Group 1: `esp-sendspin-core` v1.1.0 (server role), tests first, on a feature branch of the core

- [ ] C1. `NoiseInitiator` (+ interop test).
- [ ] C2. `ServerSession`: the opening exchange, `server/hello`, parsing `client/hello` and `client/state`, `server/time`, `stream/start|clear|end`, the audio chunk, with the fake peer of the core.
- [ ] C3. `ControllerHost` (supported commands, `client/command`, `group/update`, `server/state`).
- [ ] C4. Pairing records on the server side (unpaired first).
- [ ] C5. README of the core ("the client side and the server side"), tag `v1.1.0` (the owner tags).

## Group 1b: the shared library (decision D11, open point 5; blocked until the owner names the repo)

- [ ] L1. Move the board interface, the audio output, the sink, the Wi-Fi manager, the web helpers, the store and the event log of `esp-speaker` into the shared repo, tests first, tag; `esp-speaker` takes it by tag and its tests stay green.

## Group 2: this repo

- [ ] F1. Skeleton: `platformio.ini`, `CMakeLists.txt`, CI, `lib/server_core`.
- [ ] F2. Pure parts (tests first): timeline and pacer, chunk queue with the drop-oldest rule, ICY parser, WAV header, HTTP response parser, settings.
- [ ] F3. Input task (HTTP, ICY, decode WAV/FLAC, reconnect) and the PCM ring.
- [ ] F4. Player discovery (mDNS browse), `PlayerLink`, the group and the streaming to one player, then two.
- [ ] F5. The controller role and the announcement `_sendspin-server._tcp`.
- [ ] F6. Wi-Fi manager, captive portal, web UI and JSON API, store, event log, update (from `esp-speaker`).
- [ ] F7. Metadata (ICY title to the players), reconnect rules, per-player volume and delay.
- [ ] F7b. MP3 (minimp3 vendored, notice, a host test with a short stream) and the `LocalSink` (the output of the speaker as a member of the group, in/out in the UI).
- [ ] F8. Docs: README, API description, the capacity measured in S1, trademark notice, `THIRD_PARTY_NOTICES.md` if a decoder is vendored.
- [ ] F9. (owner, device) Listening test with two speakers; the sync offset; YAACC controller card.

## YAACC

- [ ] Y1. Nothing for play/pause/volume (the controller card exists). Later: a link to the web UI from the card of this server.
