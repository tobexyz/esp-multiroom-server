# Tasks: the Sendspin server on an ESP32

Rules: tests first; the pure parts are tested on the computer; the firmware builds in CI (PlatformIO packages are not reachable from the assistant's sandbox, so only CI builds firmware); feature branches; no pull request unless asked.

## Group 0: spikes (answer the "verify" points before the design is fixed)

- [ ] S1. **Network capacity.** On the board: N parallel TCP connections to N test sockets (or to N `esp-speaker`s), 1.41 Mbit/s each in 20 ms chunks, plus an input stream; find the number of connections without a late chunk. Record the numbers.
- [ ] S2. **Input and memory.** HTTP fetch of a WAV, a FLAC and an Icecast stream (ICY) into a PSRAM ring; decode the FLAC; check the free internal RAM and PSRAM with 6 player links.
- [x] S3. (host part done; on 2026-12-19 the owner's board streamed to a YAACC player, so the initiator works against a real player; an esp-speaker is still to try) **Noise initiator against the speaker.** A host test of the initiator against the existing `NoiseResponder` and the `noiseprotocol` script, then against a real `esp-speaker` (unpaired).

## Group 1: `esp-sendspin-core` v1.1.0 (server role), tests first, on a feature branch of the core

- [x] C1. `NoiseInitiator` (2026-12-19, core branch `feat/server-role`): shares the handshake state with the responder; tested against the responder, the independent test initiator (same bytes) and the `noiseprotocol` package (`tools/noise_initiator_cli.cpp`, `tools/noise_interop_initiator.py`).
- [x] C2. `ServerSession` (2026-12-19): server/init, the handshake, `server/hello`, `client/hello` (roles, formats, buffer capacity, unpaired access) and `client/state` of the player, `server/activate`, `server/time`, `stream/start|clear|end`, the audio chunk (timestamp, send_ahead, the client's buffer limit counted by the chunks still ahead), `group/update` and the player commands. Tested against the real client `Session` and `PlayerRole` over a simulated wire (16 tests). **Found on the way: the client session matched the `roles` of `stream/clear` and `stream/end` against `player@v1` while the specification (and the YAACC hub) name them `player`, so those two messages were ignored by the speaker and the visualizer; fixed in the core.** Not yet: pairing (a client that takes no unpaired server is refused with "pairing required"), fragmented messages from the client, FLAC out.
- [x] C3. The controller role in `ServerSession` (2026-12-19): `server/state` controller object, `client/command` with validation, `group/update`; tested against a controller client role (6 tests).
- [x] C4. Pairing records on the server side (2026-12-19, branch feat/pairing: pairing PSK flow, records, approvals, held clients, Pairing tab; code pairing later; spec in esp-sendspin-core `.claude/specs/2026-12-19-pairing/`).
- [ ] C5. README of the core ("the client side and the server side"), tag `v1.1.0` (the owner tags).

## Group 1b: the shared library (decision D11, open point 5; blocked until the owner names the repo)

- [ ] L1. Move the board interface, the audio output, the sink, the Wi-Fi manager, the web helpers, the store and the event log of `esp-speaker` into the shared repo, tests first, tag; `esp-speaker` takes it by tag and its tests stay green.

## Group 2: this repo

- [x] F1a. Skeleton of the host tests: `CMakeLists.txt` (the core at the commit of `feat/server-role`), CI (host tests), `lib/server_core`. (The firmware skeleton follows.)
- [x] F2. Pure parts (2026-12-19, tests first, 32 tests): `http` (head parser incl. the Shoutcast status line, chunked decoder, URL with the https refusal), `icy` (metadata demux), `wav` (header, extensible PCM), `timeline` (`Timeline`, `Pacer`: timestamps counted in frames, send-ahead, too-late, restart), `chunk_queue` (ring of equal slots, drop-oldest), `settings`.
- [x] F3. (2026-12-19; not tried on a board) Input: `InputPipeline` (HTTP head, chunked, ICY title, WAV header / raw PCM; only 16 bit stereo at 44.1 or 48 kHz; MP3 and FLAC are refused with a message for now) and `ByteRing` with host tests (49 in all), `input_task` (connect, redirects, reconnect with back-off, title), `stream` (the ring in PSRAM, the engine task).
- [x] F4. (2026-12-19; not tried on a board) `players` (mDNS browse of `_sendspin._tcp`, the chosen players in the settings), `PlayerLink` (dials the player, WebSocket client, `ServerSession`, a queue with drop-oldest, late join into a running stream), the Stream tab. `tools/serve_wav.py` serves a test stream (a tone, or a WAV file) in real time.
- [x] F5. (2026-12-19; not tried on a board; core `ServerSession` with 6 tests against a controller client role) The controller role: the endpoint on port 8928 (path /sendspin), announced as `_sendspin-server._tcp`; commands play, pause (= stop: a live stream has no position), stop, volume, mute (group volume spread over the players by the algorithm of the specification, `mr::applyGroupVolume`, 7 host tests); next, previous and seek are not offered; the switch *Controllers* in the Device card.
- [~] F6. Wi-Fi, captive portal, web UI and JSON API, store, log, update: **done through esp-device-kit** (2026-12-19: the first firmware has the Status tab, the Device card, `/api/status` and `/api/settings`; it is the second product on the kit). Still to come: the Input tab, the players, the local output.
- [ ] F7. Metadata (ICY title to the players), reconnect rules, per-player volume and delay.
- [x] F7b. MP3 and the local output done. **Local output (2026-12-19; not tried on a board):** `local_output` makes the DAC of the board a member of the group (the kit's `SpeakerSink` with a clock offset of 0), the Audio tab (output, volume, mute, delay, test tone, switch "play here too"), its volume counts in the group volume. MP3 done (2026-12-19; not tried on a board): minimp3 as a git submodule in `third_party/minimp3` at commit `1e6bba1` (CC0; first copied in, then replaced by the submodule on the owner's hint: a library without a manifest would have PlatformIO compile its test program), `Mp3Decoder` (frames found anywhere in the stream, ID3v2 skipped, mono made stereo, 3 KB of lookahead because minimp3 resets itself when the next header is not in the bytes it gets), the input recognises MP3 by the content type or by its first bytes; host tests with fixtures made by ffmpeg (tones, one per channel; any size of pieces gives the same audio; a 22 kHz stream is refused). 
- [ ] F8. Docs: README, API description, the capacity measured in S1, trademark notice, `THIRD_PARTY_NOTICES.md` if a decoder is vendored.
- [ ] F9. (owner, device) Listening test with two speakers; the sync offset; YAACC controller card.

## YAACC

- [ ] Y1. Nothing for play/pause/volume (the controller card exists). Later: a link to the web UI from the card of this server.

- [x] E1. End-to-end test on the computer (2026-12-20, branch feat/e2e-stream-test): ring -> `StreamEngine` -> `PlayerFeed` (new, pure: the part of `PlayerLink` between the engine and the session) -> `ServerSession` -> the real client `Session` with `PlayerRole` over a simulated wire, 10 tests (complete and in order, a 20 ms grid, two players the same chunks, late join, end, stall and restart, small buffer, late chunks, volume and mute, dropped connection). **Found on the way: a player (or the local speaker) that was added while a stream ran got the start but no chunks, because the engine only gave chunks to the members that were active when the stream started; `StreamEngine::joinMember` fixes it** (3 engine tests).
