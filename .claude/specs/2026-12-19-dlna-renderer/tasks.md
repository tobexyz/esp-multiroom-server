# Tasks

- [x] D1. FLAC input: `FlacFramer` + the pipeline kind (host tests with fixtures).
- [x] D2. Pure: xml_text, soap, didl (tests first).
- [x] D3. Pure: upnp_desc (description, SCPDs, LastChange, property sets) and ssdp (tests first).
- [x] D4. Pure: Transport state machine (tests first).
- [x] D5. Firmware: input_task playUrl/pause/resume/position/finished; dlna.cpp (SSDP, routes, glue); settings switch; Status line.
- [x] D6. Eventing: subscribers, NOTIFY task, initial event.
- [~] D7. README, CI green (2026-12-19). **Open: the owner's board test with YAACC** (not tried: SSDP, the SUBSCRIBE method of the Arduino web server, pause/resume, the end of a track).

- [x] D8. (2026-12-19, branch feat/resample-input) Other rates, 8/24/32 bit PCM, mono and 8 to 24 bit FLAC are converted instead of refused: `Resampler` (rational polyphase, Kaiser), the conversion stage of `InputPipeline`, `audio/L16` as big endian, core `FlacDecoder::setConvertDepth`. Not measured on the board: the CPU use of 192 kHz material (about 10 M multiply-adds per second).
