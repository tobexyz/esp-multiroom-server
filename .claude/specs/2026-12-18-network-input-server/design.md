# Design: the Sendspin server on an ESP32 (network input)

Normative source of the protocol: `github.com/Sendspin/spec` (the revision pinned by the sister projects; check it before the work starts). The server side is already built in Java in YAACC (`SendspinHub`,
`HubConnection`, `HubGroup`, the streamer); this design follows it, and where it is different on an ESP32 it says so. Items marked (verify) are settled by the spikes in `tasks.md`.

## Pipeline

```
 URL ──► InputTask ──► Demux/decode ──► PCM ring (PSRAM) ──► Timeline/Pacer ──► Group ──┬─► PlayerLink 1 ─► player
 (HTTP)  (reconnect,    (WAV header,     (a few seconds)      (chunks of 20 ms,         ├─► PlayerLink 2 ─► player
          ICY title)     FLAC, later MP3)                       server timestamps)       └─► ...
```

- **InputTask** (one task): an HTTP/1.1 client on a plain socket (`Icy-MetaData: 1`, redirects, chunked or not), reads the body, strips the ICY metadata blocks (`icy-metaint`) and hands the audio to the decoder and the
  title to the metadata path. Errors give the state `error` and a reconnect with back-off (1 s, 2 s ... 30 s).
- **Demux / decode**: WAV (a header, then PCM) and raw PCM with the format set in the UI; FLAC through the decoder of the core (`flac.h`); MP3 through minimp3 (vendored in `lib/`, public domain / CC0, notice in `THIRD_PARTY_NOTICES.md`; D2). The result is PCM 16 bit stereo at the stream's rate (44.1 or 48 kHz).
- **PCM ring** in PSRAM (4 MB, about 23 s of 44.1 kHz stereo 16 bit). It decouples the network from the pacing and gives the "buffering" state.
- **Timeline / pacer**: the server's clock is `esp_timer_get_time()` (µs, monotonic). When a stream starts, `t0 = now + lead`; chunk *n* of 20 ms gets the timestamp `t0 + n*20 ms` (counted in frames, not in time of arrival, so
  there is no drift). The pacer sends chunks no earlier than `timestamp - send_ahead`, where `send_ahead` is limited by the smallest `buffer_capacity` of the group (a player says it in `client/hello`) and by `lead`.
  This also keeps a file from a plain HTTP server (which arrives faster than real time) from filling the players. A radio stream is real-time anyway.
- **Local member** (G8): a `LocalSink` in the group, fed from the same timeline without a WebSocket: it uses the output of `esp-speaker` (`audio_out`, the board interface, the output delay and the DMA timing of the I2S callback)
  and plays chunk *n* at `t0 + n*20 ms + output delay`. The server clock is the local clock, so the offset filter of the speaker is not needed (identity mapping); what stays is the sink with its buffer and the rate switch (44.1 / 48 kHz).
  The code is shared with `esp-speaker` (open point 5, decision D11).
- **Group**: one group, one timeline, the members are the connected players that the owner ticked. A new member joins at the running timeline (it gets `stream/start` with the format, then the chunks from the current
  position); a leaving member is dropped without a pause for the others.
- **PlayerLink** (one per player): a WebSocket + the server session (below), a bounded queue of chunks. A player that can not keep up (the queue is full for more than a set time) loses its **oldest** chunks and is flagged
  "late" in the UI; it never blocks the others (YAACC's stream report found this to be the failure to avoid: one slow member stopped the group).

## Protocol parts that are new in `esp-sendspin-core` (v1.1.0)

The core is the **client** side today (`NoiseResponder`, `Session` with `client/init`, the roles `player` and `visualizer`, the clock **client**). The server needs, written once in the core and tested with its CMake host tests and its fake peer:

| Piece | What | Reference |
|---|---|---|
| `NoiseInitiator` | the initiator of `Noise_KKpsk2_25519_ChaChaPoly_SHA256`, prologue = the bytes of `client/init` + `server/init`; the transport mode already exists (`NoiseTransport`) | tested against the existing `NoiseResponder` and the `noiseprotocol` interop script |
| `ServerSession` | the server end of one connection: reads `client/init`, sends `server/init`, the handshake, `server/hello`, reads `client/hello` (roles, `supported_formats`, `buffer_capacity`, `supported_commands`), activation, `client/state` (volume, mute, output delay, lead), answers `client/time` with `server/time`, sends `stream/start|clear|end`, builds the binary audio chunk (id 4: timestamp + audio), `group/update`, `server/state` (controller, metadata) | `HubConnection` in YAACC |
| `ServerClock` | the server clock for `server/time` (needs only a µs source from the owner, like `SessionHooks::nowMicros`) | `ServerTime` in YAACC |
| `ControllerHost` | the controller role: `supported_commands` and the parser of `client/command` into an interface the firmware implements (play, pause, volume, mute, ...) | `ControllerHost` in YAACC |
| pairing | the pairing PSK record of a player and the unpaired mode on the server side; code (CPace) pairing later | the pairing store of YAACC |

The legacy unencrypted mode is **not** implemented (it exists in YAACC for one addon only).

## Network capacity (verify: spike S1)

Every player is its own TCP connection with the same PCM: 44.1 kHz × 16 bit × 2 = **1.41 Mbit/s per player** (48 kHz: 1.54). The ESP32-S3 Wi-Fi sends in practice 15 to 25 Mbit/s of TCP in good conditions, less with
several connections and a busy 2.4 GHz band, and the input stream and the web UI share the same radio. My estimate is **4 to 6 players with PCM**; it is a guess until spike S1 measures it. FLAC to the players would cut the
traffic to roughly 60 % but costs an encoder on the ESP (D4: later). The number of players is a setting with a limit set from the measurement.

## Memory (verify)

PCM ring 4 MB + per player a queue of about 1 s (176 KB) + one task stack each + the WebSocket and Noise state: about 6 MB of the 8 MB PSRAM at 6 players. Internal RAM is the scarce one (Wi-Fi, TCP buffers, mbedTLS later); the
tasks and the queues that can live in PSRAM do.

## Control, web and discovery

- **mDNS**: `_sendspin-server._tcp` (the server announces itself, for clients that dial servers: YAACC's controller, other players in client-initiated mode) and `_http._tcp`; the browse of `_sendspin._tcp` finds the players (the speakers listen and announce, as `esp-speaker` does).
- **Controller role**: a client that dials the server's endpoint (`/sendspin`, port 8928 like the players) with the role `controller@v1` gets `supported_commands` and the state of the group. YAACC already does exactly this
  with a "Sendspin server" card, so **no YAACC change is needed for play/pause/volume**.
- **Web UI and JSON API** (own, documented in the README): `GET /api/status` (input state, title, rate, buffer fill, players with state, volume, late counter), `POST /api/input` (`{url, format}`), `POST /api/play`,
  `POST /api/stop`, `POST /api/volume`, `GET /api/players` (found players), `POST /api/players/{id}` (join, leave, volume, mute, delay, pair), `POST /api/local` (the local output on/off, volume), `GET /api/log`. With a web password set (D12) every `/api` call and the pages need it (HTTP Basic, user `admin`). The pages, Wi-Fi manager (best-AP selection and roaming),
  settings store, event log and password are those of `esp-speaker`: copied for the first version (both repos are GPL-3.0); a shared library is a later cleanup (open point 5).
- **Why not YXC**: see `decisions.md` D3.

## Layout of the repository

`platformio.ini` (pioarduino, the board of `esp-speaker`, `lib_deps` pins `esp-sendspin-core` by tag), `src/` (glue: `main`, `input_task`, `player_link`, `web_server`, `wifi_manager`, `store`, `event_log`), `lib/server_core/` (pure C++17:
timeline and pacer, chunk queue, ICY parser, WAV header, HTTP response parser, settings; host-tested with CMake like `lib/speaker_core`), `test/`, `CMakeLists.txt` (host tests), CI workflow (host tests + `pio run`).
