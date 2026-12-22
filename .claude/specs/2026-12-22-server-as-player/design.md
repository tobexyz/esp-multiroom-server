# The server as a Sendspin player (I2 of the network input server): design

Status: **design only, nothing is built** (2026-12-22). Written so that the owner can decide before any code is written. Facts below that come from the code are named; numbers that are
estimates or guesses are marked *(estimate)*; things to check in the Sendspin specification are marked *(check)*.

## 1. What and why

The device already plays the group's stream on its own DAC (`local_output`: a member of the group, clock offset 0). This item makes the same board **also a normal Sendspin player**: a card of
its own in YAACC and Music Assistant (mDNS `_sendspin._tcp`), and another Sendspin server (Music Assistant, YAACC's hub) can stream to its DAC.

Not in scope: playing another server's stream *to the group's players* (a relay), and the player role of the server being on by default.

## 2. What exists and is reused

| Piece | Where | Use here |
|---|---|---|
| Client `Session`, `PlayerRole`, `sync` controller, FLAC decoder | core | the same code that esp-speaker runs |
| `SpeakerSink` (ring in PSRAM, sync controller, `audio_out::Source`) | esp-sendspin-device | the sink of the new role |
| identity (public key as client id), pairing (token, code, records, window gesture), pairing web page helpers | esp-sendspin-device | the pairing of the new endpoint; one identity and one set of records for the device |
| the listener task + mDNS announcement of a player | esp-speaker `sendspin_server.cpp` (about 670 lines for the whole speaker) | to be moved into esp-sendspin-device (so that speaker and server share it) or copied |
| `audio_out::setSource(Source*)`, `setRate(rate)` | kit | one source at a time; the rate is switched when a stream starts |
| `link_rules.h` (take over a stale connection) | esp-sendspin-device | the same rule for the new endpoint |

## 3. Decisions to take (with a recommendation)

**D1. Endpoint.** The server already listens on port 8928, path `/sendspin`, for *controllers that dial it* (`_sendspin-server._tcp`). A player endpoint is the other direction
(`_sendspin._tcp`: a server dials the device). Recommended: **a second listener on its own port (8929)**, its own task (the speaker's has a 16 KB stack), announced as `_sendspin._tcp`. Telling
the two apart by the first message on one port is possible but mixes two Noise roles on one socket for no gain.

**D2. The one DAC.** Two things want it: the group's own stream (`local_output`, when *play here too* is on) and a stream from another server. Recommended: a setting
**"When another server streams to this device"** with *the group wins* (default), *the other server wins*, *the newer stream wins*. A pure rule `dacOwner(setting, groupPlaying,
externalPlaying, whoStartedLast)` (like `link_rules.h`: pure, host-tested, no Arduino). The loser does not play: the arbiter switches `audio_out::setSource` between the group's sink and the
sink of the player role, and the sink of the loser is flushed (its chunks are dropped, not queued). What the other server's controller shows for a stream that is not played is *(check)*:
the player's `client/state` can report that it is not synchronised; whether the spec has a better word is to be read before the code is written.

**D3. Off by default.** The role is a switch (**Device card: "Be a Sendspin player"**), off. (The device does not change the behaviour of anyone's setup on its own.) Name of the card: the device
name of the server.

**D4. Pairing.** The device is the *client* here, so it needs what the speaker has: the token page and the code page (esp-sendspin-device has both), the BOOT-button gesture for the pairing
window. The identity and the records are the ones of the device layer, shared with the controller endpoint (which uses the same public key as the server's identity: to be confirmed that the
server's identity and the client id may be the same key *(check in `identity.cpp`)*). If they cannot be the same, the device has two keys and two sets of records; that is more state but no new
mechanism.

**D5. The ring.** The speaker's ring is 3 MB of PSRAM (16 s). The server's PSRAM today *(estimates from the numbers in the code)*: audio ring 2 MB, about 0.44 MB per player at the buffer of
1.5 s (8 players: about 3.5 MB), analysis 50 KB while a display streams, so about 5.6 MB of 8 MB, and the heap of the TLS stream, the web server and the buffers come out of what is left.
Recommended: the ring of the player role is **1 MB, allocated only while the role is switched on** (about 5 s of decoded 48 kHz stereo; the announced buffer capacity is half of that, as
`SpeakerSink::kAnnouncedCapacity` does, because FLAC is counted as sent), and **the number of players or the buffer gives way**, not the ring: with 8 players and the role on, 1.4 MB of
PSRAM stay for everything else, which has to be measured at the board test before this is accepted. If it does not fit, the role is refused with a message ("not enough memory with this
many players") rather than starting and failing in the middle of a stream.

**D6. Internal heap.** One more task (16 KB stack *(estimate, the speaker's)*), one more socket, the decoder for FLAC (about 20 to 40 KB *(estimate)*) and the sync controller. The board
test of the AAC work (`docs/board-test.md`) writes down the free internal heap with three players; the answer is needed before this is built.

**D7. CPU.** The device would decode a FLAC stream from another server (about 1 ms of a core per 20 ms chunk on the S3 *(estimate, not measured)*) while it encodes FLAC for its own
players and plays its own stream. With *the group wins* the decoder is idle while the group plays, so the sum does not occur in the default setting; with *the other server wins* the group's
own input keeps running (the players still get it) and the two do add up.

## 4. Pieces and tests (tests first, as in the other tasks)

1. **Pure rule** `dacOwner(...)` and the **ring sizing** `playerRingBytes(freePsram, players, bufferMs)` in `lib/server_core`: host tests with mutation checks. Can be done before any board.
2. **Move the player endpoint** (listener task, mDNS, takeover rule, the session loop) from esp-speaker into esp-sendspin-device as a reusable unit with hooks (client id, pairing, sink,
   observer). esp-speaker then uses it from there (its behaviour must not change: its CI and the owner's board test). This is the largest and riskiest step because it touches a product that
   works; it is only worth doing if the code is really the same, which a diff of `sendspin_server.cpp` against what the server needs has to show first.
3. **Server glue**: the switch and the rule in the settings (`Settings.playerRole`, `Settings.externalPolicy`, API and page), the Device card, the arbiter between the two sources, the status on
   the Status tab (state, server, codec, queued ms, underruns).
4. **Docs** (README, `docs/api.md`, `docs/board-test.md`: the checklist for the first run: card appears in YAACC, pairing by token and by code, the group wins and the other server wins, the
   heap and PSRAM numbers with 3 and 8 players).

Order: 1 now (no hardware), 2 after a look at the diff, 3 and 4 after the board test of the existing features has given the heap and PSRAM numbers.

## 5. Risks

- Memory is the main risk (D5, D6); the plan above is to measure first and to refuse the role cleanly, not to hope.
- Moving code out of esp-speaker can break the product that works; the step has its own go/no-go (step 2).
- Two Noise roles in one firmware (responder on 8928 for controllers, the client endpoint on 8929): the pairing records are shared, so a `server/unpair` on one must not remove records the other
  needs; to be checked against `pairing_records` before step 3.
- The behaviour of other servers when the player does not play a stream it was given (D2) is *(check)* and may need the arbiter to refuse at `stream/start` instead.
