# esp-multiroom-server

A **Sendspin server** on an ESP32: it takes an audio stream from the **network** and sends it, in sync, to the Sendspin players of the network (for example [esp-speaker](https://github.com/tobexyz/esp-speaker),
YAACC on a phone, or any other player).

> **Status.** Nothing is built yet. This branch holds the specification: `.claude/specs/2026-12-18-network-input-server/`.

Sister projects: [esp-sendspin-core](https://github.com/tobexyz/esp-sendspin-core) (the protocol, shared), [esp-speaker](https://github.com/tobexyz/esp-speaker) (a player),
[esp-musicvisualizer](https://github.com/tobexyz/esp-musicvisualizer) (a visualizer).

## License

GNU General Public License version 3 (see `LICENSE`).

## Trademarks

Sendspin is a trademark of the Open Home Foundation. This project is independent: it is not affiliated with, endorsed by or certified by the Open Home Foundation. It implements the open
Sendspin protocol and names it to say what it is compatible with (see the [trademark policy](https://github.com/Sendspin/spec/blob/main/TRADEMARKS.md)).
