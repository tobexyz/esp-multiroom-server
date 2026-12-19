# esp-multiroom-server

A **Sendspin server** on an ESP32: it takes an audio stream from the **network** and sends it, in sync, to the Sendspin players of the network (for example [esp-speaker](https://github.com/tobexyz/esp-speaker),
YAACC on a phone, or any other player).

> **Status.** Under construction: the network input (HTTP/HTTPS, MP3, WAV, PCM, playlists), players, the speaker of the board and a Sendspin controller endpoint work on the boards of the owner;
> pairing and approval of clients are new (branch `feat/pairing`). The specification is in `.claude/specs/2026-12-18-network-input-server/`.

Sister projects: [esp-sendspin-core](https://github.com/tobexyz/esp-sendspin-core) (the protocol, shared), [esp-speaker](https://github.com/tobexyz/esp-speaker) (a player),
[esp-musicvisualizer](https://github.com/tobexyz/esp-musicvisualizer) (a visualizer).

## Pairing and approval

All connections are encrypted. Without pairing, nobody proves who the other side is, so the server only plays to a client that you approved (or paired) and only lets a controller in that you approved (or paired).

* **Players** (found on the network, ticked on the *Stream* tab): the first device that connects under a ticked name is approved and remembered as that player; another device under the
  same name is held at *waits for your approval* on the *Pairing* tab.
* **Controllers** (YAACC and others that dial this server): held until you approve them or pair them. YAACC does not take unpaired servers by default, so it waits at *needs pairing*.
* **Pairing** with the Pairing PSK method: copy the **token** of the device (`SP:0...`: web page of esp-speaker or esp-musicvisualizer, System tab, Pairing card; YAACC: its Sendspin settings)
  and paste it into *Pairing > Pair with a token*. A connected client pairs at once, others when they connect. Both sides then keep a shared secret (a long-term PSK); the *Pairing* tab lists the
  pairings and unpairs. A client that lost its pairing is held at *has lost its pairing* and can be paired again with its token.
* Pairing with a code (static, dynamic) is not implemented yet.

The pairings, approvals and the remembered players are in the flash (up to 16 pairings); the tokens you paste are kept in RAM until the pairing happens. A factory reset erases all of it.

## Build

The MP3 decoder is a git submodule: `git clone --recurse-submodules https://github.com/tobexyz/esp-multiroom-server` (or `git submodule update --init` in an existing clone).
Then `pio run` builds the firmware and `cmake -S . -B build && cmake --build build && ctest --test-dir build` the tests on the computer.

## License

GNU General Public License version 3 (see `LICENSE`).

## Trademarks

Sendspin is a trademark of the Open Home Foundation. This project is independent: it is not affiliated with, endorsed by or certified by the Open Home Foundation. It implements the open
Sendspin protocol and names it to say what it is compatible with (see the [trademark policy](https://github.com/Sendspin/spec/blob/main/TRADEMARKS.md)).
