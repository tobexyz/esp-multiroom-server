# Decisions: the Sendspin server on an ESP32

Taken in the analysis of 2026-12-18, with the owner's answers where marked. Everything else can be changed before the build.

- **D1. First input = the network (owner, 2026-12-18): a URL.** A stream from an HTTP URL (internet radio, a plain stream or file). Line-in comes later (an I2S ADC is needed; the YB-ESP32-S3-DAC has only a DAC).
- **D2. Formats (owner, 2026-12-18: agreed):** WAV/PCM and FLAC (the core has the FLAC decoder) and **MP3 through minimp3** (public domain / CC0), vendored under `lib/minimp3` with its notice in `THIRD_PARTY_NOTICES.md`. AAC is out (large decoders, patent licences).
- **D3. Not YXC.** The Sendspin controller role covers play, pause, volume and mute. The rest goes through an own small JSON API and web UI. YXC (Yamaha Extended Control) was considered and rejected: it models a receiver with zones and inputs;
  in its grouping the controller talks to each client device's own YXC interface, so the ESP would have to emulate a YXC device for every Sendspin player; existing controllers (Home Assistant, the manufacturer's app) call many endpoints and
  find the device by UPnP/SSDP, so a partial implementation breaks them; the interface is a manufacturer's and its documents are not public; a server that presents itself as a Yamaha device would use the trademark in the way the YAACC project
  deliberately avoids (nominative use only). Home Assistant users can later get MQTT discovery.
- **D4. Players get PCM at first.** The same 16-bit PCM the player lists in its formats. FLAC encoding on the ESP is a later optimisation if the measurement of the capacity needs it.
- **D5. The server role is built in the core library** (`esp-sendspin-core`, v1.1.0), not in this repo: the ESP speaker and the visualizer share the connection code, and the host tests and the fake peer of the core are where the protocol is tested.
- **D6 (changed 2026-12-19, after the first board test): https is played.** The certificate is checked against the roots of the Arduino core (`useBuiltinCACertBundle`), unless the user ticks *Do not check https* (self-signed). Playlists (.m3u, .pls) are followed to the stream they name; HLS is refused. Original text: **HTTP first, HTTPS later.** Certificate checking on an ESP needs a certificate bundle and RAM; the first version streams plain HTTP. An `https://` URL is refused with a message, not played unchecked.
- **D7. Server-initiated mode.** The server dials the players it finds by `_sendspin._tcp` (the mode the protocol recommends, the one YAACC's hub uses, and the one the speaker and the visualizer listen for). Players that dial the server (client-initiated) are accepted later.
- **D8. One group in version 1.** One timeline; many groups need a source per group.
- **D9. Later ideas, not in version 1:** more inputs, FLAC to the players, HTTPS, a library of presets (radio stations) in the UI, MQTT for Home Assistant.
- **D10. Branch rules as in the sister projects:** feature branches only, merge to `main` when the owner says so, tests first, commit messages without trailers, no pull request unless asked.

- **D11. The server is also a speaker (owner, 2026-12-18: yes).** The board's DAC is a member of the group (`LocalSink`, G8); it can be switched off. It reuses the output code of `esp-speaker`.
- **D12. Name (owner, 2026-12-18):** the device and the mDNS host are `esp-multiroom-server` (`esp-multiroom-server.local`); the default device name is "ESP Multiroom Server".
- **D13. Web password:** see "Open points" 4 (explained to the owner; the proposal is the speaker's model).

## Open points for the owner

4. **Web password.** The speaker has an *optional* password: empty by default (the pages and the API are open on the LAN), set on the System tab (user `admin`, HTTP Basic on the pages and on every `/api` call); a held BOOT button erases it. The proposal for the server is the same, with two additions:
   a banner in the UI while no password is set (the server fetches any URL it is given and steers every speaker of the group, so an open device lets anyone on the LAN do that), and the Sendspin controller endpoint is **not** covered by this password but by the Sendspin
   pairing / unpaired switch (a different mechanism, for controller clients). A stricter alternative is to force a password at the first setup. Decision wanted: the speaker's model (proposed), or a forced password?
5. **Shared code (owner said "yes", not yet clear which).** With the local speaker (D11) the server needs the output of `esp-speaker` (board interface, DAC, I2S, sink) as well as the web / Wi-Fi / store / event-log code. The proposal is a shared library in a new repo
   (name wanted, e.g. `esp-device-kit`) that both firmwares take by tag, the way they take the core. The new repo has to be created by the owner (the assistant can only work in repos attached to the session).
