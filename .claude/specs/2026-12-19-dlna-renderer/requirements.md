# DLNA / UPnP renderer on the server

## Why
YAACC, and every UPnP control point (BubbleUPnP, Kodi, VLC, foobar2000, Windows "Cast to device"), plays a track on a *renderer*: a device that announces itself with SSDP as
`urn:schemas-upnp-org:device:MediaRenderer:1` and takes `SetAVTransportURI` + `Play`. The server has a network input already; a renderer front end makes it appear in "Play on…" and
feeds the same input. The renderer is one more way to choose the input, next to the address on the Stream tab.

## Scope (this work)
- SSDP: answer M-SEARCH, announce (alive every 15 min, max-age 30 min), UUID that is stable (made from the key of the device).
- Device description and the three services of a MediaRenderer:1: **AVTransport:1**, **RenderingControl:1**, **ConnectionManager:1** (descriptions, SOAP control).
- Eventing (SUBSCRIBE, UNSUBSCRIBE, NOTIFY with `LastChange`) so that control points see the state without polling.
- Actions: SetAVTransportURI, Play, Pause, Stop, GetTransportInfo, GetPositionInfo, GetMediaInfo, GetDeviceCapabilities, GetTransportSettings, GetCurrentTransportActions;
  GetVolume, SetVolume, GetMute, SetMute, ListPresets; GetProtocolInfo, GetCurrentConnectionIDs, GetCurrentConnectionInfo. Seek, Next, Previous answer with the UPnP errors for "not available".
- Volume and mute are the **group** volume and mute (the same as a Sendspin controller sets).
- The title from the DIDL-Lite metadata is shown as the title of the stream (ICY titles still override).
- **FLAC input** (the core decoder), because DLNA servers serve FLAC: 16 bit, mono or stereo, 44.1 or 48 kHz (anything else is refused with the reason, like MP3 and WAV).
- A switch *DLNA renderer* in the Device card (default on), a line in the Status tab.

## Out of scope
SetNextAVTransportURI (gapless), Seek (a track is read in one pass), playlists of the control point (the control point sends the tracks one by one), video and images, UPnP AV *server* (media
library), authentication (UPnP has none: that is why there is a switch), IPv6, 24-bit and 96 kHz FLAC, resampling.

## Acceptance
- On the computer: SOAP parsing, XML building (well-formed), SSDP messages, DIDL title, the state machine of the transport, FLAC in the input (fixtures made with `flac`/`ffmpeg`) are tested.
- In CI the firmware builds. On the board (owner): the server is listed by YAACC ("Play on…" and the renderer list), a track of a DLNA server plays on the group, pause and resume, stop,
  volume, the end of a track returns the transport to STOPPED so that the control point goes on with the next.
