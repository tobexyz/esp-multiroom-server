# The interfaces of esp-multiroom-server

Three kinds: the **web API** (JSON over HTTP, port 80, used by the web page), the **Sendspin endpoint** (WebSocket, port 8928, for controllers) and the **DLNA/UPnP renderer** (SSDP and SOAP). All
JSON bodies are UTF-8; an answer to a request that failed is `{"ok":false,"error":"..."}` with a status of 400 (bad request), 401 (password), 404, 409 (not possible now) or 503.

## Web API

If a password is set, every route needs HTTP Basic authentication, user `admin`. UPnP and the captive-portal probes need none.

| Route | Method | Body | Answer |
|---|---|---|---|
| `/` | GET | | the page |
| `/api/status` | GET | | `fw`, `name`, `uptime`, `heap` (free internal memory), `heapBlock` (its largest block), `heapMin` (the lowest free internal memory since the start), `cpu0` and `cpu1` (the load of the cores in percent over the last 5 s, -1 before the first), `psram`, `wifi{ssid,ap,ip,...}`, `input{state,error,title,station,format,bytes,reconnects,...}`, `players[]` (each with `state`, `error`, `chunks`, `late`, `dropped`, `refused`, `codec`: `flac` or `pcm` while a stream runs to it, and for a device with the visualizer role `visualizer`, `player`, `vizFrames` and `vizDropped`), `controllers`, `dlna{...}`, `audio{...}`, `log[]` |
| `/api/settings` | GET | | the settings (no password: `hasPassword`) |
| `/api/settings` | POST | a patch: any of `deviceName`, `webPassword`, `controller`, `dlna`, `httpsInsecure`, `inputUrl`, `autoplay`, `flac`, `visualizer`, `stations`, `bufferMs`, `players`, `manualPlayers`, `playerDelays`, `localOutput`, `output`, `volume`, `muted`, `outputDelayMs` | `{ok, settings, needsRestart}`; nothing changes if one member is wrong |
| `/api/play` | POST | | starts the address of the settings |
| `/api/stop` | POST | | stops the input |
| `/api/tone` | POST | `{channel:"left"\|"right"\|"both"}` | plays the test tone on the speaker of the board |
| `/api/players/scan` | POST | | searches for players now |
| `/api/player` | POST | `{id, volume?, muted?, delayMs?}` | the volume (0-100) and mute of one player, and its output delay (0-5000 ms; `null`: the player keeps its own); 409 if the player is not connected or does not take it |
| `/api/pairing` | GET | | `clients[]` (`source`, `id`, `name`, `product`, `state`, `hold`, `paired`, `token`, `offersCode`, `codeState`, `deviceMessage`) and `records[]` |
| `/api/pairing/token` | POST | `{token}` | pairs a client with its `SP:0...` token |
| `/api/pairing/approve` | POST | `{id}` | approves a client for unpaired access |
| `/api/pairing/unpair` | POST | `{id}` | unpairs (a connected client is told) |
| `/api/pairing/code` | POST | `{id}` starts the static-code pairing; `{id, code}` types the 8 digits | |
| `/api/wifi/scan` | GET | | `{scanning}` or `{scanning:false, networks:[{ssid,rssi,secured}]}` |
| `/api/wifi` | POST | `{ssid, password}` | saves the network and restarts |
| `/api/reboot`, `/api/reset` | POST | | restart; factory reset (settings, network, pairings; the identity stays) |
| `/api/update` | POST | multipart `firmware` (.bin) | updates and restarts |

The settings, in short: `inputUrl` is an http:// or https:// address (MP3, FLAC, WAV, raw PCM, or a .m3u/.pls that names one); `players` the ids of the players of the group (at most 8);
`playerDelays` an object id → ms; `autoplay` plays the address again after a restart (off by default).

## Sendspin endpoint (controllers)

`ws://<host>:8928/sendspin`, announced as `_sendspin-server._tcp` (switch *Controllers*) with the TXT keys `path`, `name` and `parallel=1` (this server takes a phone's controller beside the player it dials on that phone; YAACC then keeps both). The connection is encrypted (Noise `KKpsk2`, both cipher suites). A client that offers `controller@v1` gets
`supported_commands` (`play`, `pause` = stop, `stop`, `volume`, `mute` where a player can) and the volume and mute of the group; `metadata@v1`: the title and artist of the stream (a station's
"Artist - Title" is split), the station as the album, and the position of a running stream. Clients are held until you approve or pair them (see the README).

`_yaacc_group@v1` (see [yaacc-roles-for-sendspin](https://github.com/tobexyz/yaacc-roles-for-sendspin)): the state (`max_groups` 1, `max_players` 8, the players that are connected in the one group,
the others in `pending_players`) and the commands `add_player` (`host`, `port`, optional `path` and `name`; a `group_id` is needed once a group exists, because a command without one asks for a second
group) and `remove_player`. `move_player` and `rename_group` are not offered. The speaker of this device (the DAC of the board) is a player of the group with the id `local` while *play here too* is on: `remove_player` for it switches it off, `add_player` with the address of the server itself switches it on. The result of a command is the next state; a command that cannot work is ignored. `manualPlayers` in the settings
(`id`, `host`, `port`, `path`, `name`) holds the addresses of the players that were added this way; an entry goes when its id leaves `players`.

The server dials the players it finds as `_sendspin._tcp` (server-initiated mode). Players that dial the server are not accepted yet.

## DLNA / UPnP

MediaRenderer on `http://<host>/upnp/desc.xml` (services AVTransport, RenderingControl, ConnectionManager under `/upnp/<name>.xml`, `/control`, `/event`), announced by SSDP on UDP 1900. No authentication.
See the README for the actions and formats.
