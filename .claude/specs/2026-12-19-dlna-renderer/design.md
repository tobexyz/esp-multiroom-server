# Design

## Pure parts (lib/server_core, host tests)
- `xml_text`: escape and unescape of the five XML entities and numeric references; a tiny extractor of the text of an element by local name (namespace prefixes ignored).
- `soap`: `parseAction(soapActionHeader, body) -> {serviceType, action, args}`; `response(serviceType, action, out args)`; `fault(code, description)`.
- `didl`: title, creator/artist and the `res` duration and protocolInfo of a DIDL-Lite text.
- `upnp_desc`: the device description (name, UDN, version), the SCPD texts of the three services (static), the `LastChange` documents, the property sets of the events.
- `ssdp`: `NOTIFY` messages (alive, byebye) for the 5 notification types of a MediaRenderer, the M-SEARCH parse (ST, MX) and the answer for an ST.
- `transport` (`mr::Transport`): the state machine of AVTransport (NO_MEDIA_PRESENT, STOPPED, PLAYING, PAUSED_PLAYBACK, TRANSITIONING), the current URI and metadata, the actions with their UPnP error
  codes (701, 702? no: 701 transition not available, 710 seek mode not supported, 714 illegal MIME, 718 invalid InstanceID), the position (seconds played, duration from the DIDL), the change flags for events.
  It talks to an `Output` interface (start(url), pause(), resume(), stop()) and is told `onEnded()`, `onError(text)`, `onPlaying()`.
- FLAC input: `FlacFramer` cuts the byte stream into frames (header and metadata blocks skipped; a frame ends where the next one starts and the CRC-16 of the decoder verifies), `InputPipeline` gets the kind Flac.

## Firmware (src)
- `dlna.cpp`: UDP multicast 239.255.255.250:1900 (task), the HTTP routes on the existing web server (no password: UPnP control points cannot give one), the subscribers (up to 4 per service) and the
  NOTIFY sender (a small task with a queue), the glue from `Transport` to `input_task` (play URL, pause, resume, stop, position) and to `group` (volume, mute).
- `input_task`: `playUrl(url, title)` (the address is not stored in the settings), `pause()`/`resume()` (stop reading the socket, end the stream; on resume the stream starts again from what is read next),
  frames counted for the position, a *finished* counter when a track was played to its end.
- The renderer is on when the setting `dlna` is on (default on); SSDP byebye when it is switched off (needs no restart).

## Decisions
- Pause keeps the HTTP connection open and stops reading: the players are told stream/end at once; on resume the audio goes on from the socket (up to a second of audio that was in the ring is skipped). A server that
  closed the connection meanwhile makes Play start the track again from the beginning.
- The control URLs are the same server as the web UI (port 80); the captive-portal redirect only applies on the setup network.
- UDN: `uuid:` + the first 16 bytes of SHA-256 of the public key of the device, as a version 5 UUID.
- Errors follow UPnP DA 1.0 (`UPnPError` in the SOAP fault).
