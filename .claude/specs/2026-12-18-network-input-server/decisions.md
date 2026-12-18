# Decisions: the Sendspin server on an ESP32

Taken in the analysis of 2026-12-18, with the owner's answers where marked. Everything else can be changed before the build.

- **D1. First input = the network (owner, 2026-12-18): a URL.** A stream from an HTTP URL (internet radio, a plain stream or file). Line-in comes later (an I2S ADC is needed; the YB-ESP32-S3-DAC has only a DAC).
- **D2. Formats:** WAV/PCM and FLAC first (the core has the FLAC decoder; both are lossless and cheap on the CPU). **MP3 next**, because most internet radio is MP3 or AAC: it needs a decoder, and the core promises "no third-party code"
  (the options: minimp3, public domain / CC0, vendored with a notice in `THIRD_PARTY_NOTICES.md`; or an own decoder, which is a large piece of work). Open point 1. AAC is out (its decoders are large and have patent licences).
- **D3. Not YXC.** The Sendspin controller role covers play, pause, volume and mute. The rest goes through an own small JSON API and web UI. YXC (Yamaha Extended Control) was considered and rejected: it models a receiver with zones and inputs;
  in its grouping the controller talks to each client device's own YXC interface, so the ESP would have to emulate a YXC device for every Sendspin player; existing controllers (Home Assistant, the manufacturer's app) call many endpoints and
  find the device by UPnP/SSDP, so a partial implementation breaks them; the interface is a manufacturer's and its documents are not public; a server that presents itself as a Yamaha device would use the trademark in the way the YAACC project
  deliberately avoids (nominative use only). Home Assistant users can later get MQTT discovery.
- **D4. Players get PCM at first.** The same 16-bit PCM the player lists in its formats. FLAC encoding on the ESP is a later optimisation if the measurement of the capacity needs it.
- **D5. The server role is built in the core library** (`esp-sendspin-core`, v1.1.0), not in this repo: the ESP speaker and the visualizer share the connection code, and the host tests and the fake peer of the core are where the protocol is tested.
- **D6. HTTP first, HTTPS later.** Certificate checking on an ESP needs a certificate bundle and RAM; the first version streams plain HTTP. An `https://` URL is refused with a message, not played unchecked.
- **D7. Server-initiated mode.** The server dials the players it finds by `_sendspin._tcp` (the mode the protocol recommends, the one YAACC's hub uses, and the one the speaker and the visualizer listen for). Players that dial the server (client-initiated) are accepted later.
- **D8. One group in version 1.** One timeline; many groups need a source per group.
- **D9. Later ideas, not in version 1:** the server also plays on its own DAC as a member of the group (a speaker with the server in it), more inputs, FLAC to the players, HTTPS, a library of presets (radio stations) in the UI, MQTT for Home Assistant.
- **D10. Branch rules as in the sister projects:** feature branches only, merge to `main` when the owner says so, tests first, commit messages without trailers, no pull request unless asked.

## Open points for the owner

1. MP3: vendor minimp3 (CC0) with a notice, or write a decoder? (decides how soon radio streams work)
2. Should the server also be a speaker (D9) in the first hardware version, so that one board can be tried alone?
3. The name of the device and the mDNS host: `esp-multiroom` and the default name "ESP Multiroom Server"?
4. A web password by default (like the speaker) and does the API need the same login?
5. Copy the web/Wi-Fi/store code of `esp-speaker`, or move it into a shared library now?
