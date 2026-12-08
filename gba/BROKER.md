# The file-transfer broker: design

Status: **design, not built.** Written 2026-12-08 from the sources named
below; nothing here has run yet. `PROGRESS.md` says how far it has got.

## What it is for

The editor runs on the GBA; files live on a computer. `.pk3` import and
export, and anything else that needs the computer, go through a Python
program on the computer, the **broker**, over the link port, after the
multiboot image is loaded (the owner's decision, 2026-12-08). The broker
works with both a **GB-Link** adapter and a **gbagate** board. The editor
shows such options only once it has found the broker; never as a dead menu
item.

## The path

```
GBA (the editor) --link cable--> adapter --USB or WiFi--> broker (Python) --> files
```

A gbagate board is a GB-Link adapter to its hosts: the same USB IDs,
commands, modes and status words (gbagate `doc/GBLINK.md`). So one protocol
reaches both: GB-Link's **GBA link relay, mode 0x01**, the mode the netplay
bridge and Celio use. The broker needs no gbagate-only feature, and gbagate
needs no change.

Transports for the broker, all carrying the same GB-Link byte stream:

| transport | GB-Link | gbagate |
|---|---|---|
| USB CDC-ACM, `'GB'` framing (`47 42 | ch | len LE | payload`; channel 0 command, 1 data, 2 status) | yes | yes |
| USB vendor interface (EP1 commands/status, EP2 data) | yes | yes |
| WebSocket `ws://<board>/gblink` (the CDC stream) | no | yes |
| gbagate's host simulator (`test/gblink_sim`, `simdrv.Sim`) | for tests | for tests |

## What mode 0x01 does (read from the firmware)

Sources: GB-Link firmware 2.2.7 (gbagate `main`,
`third_party/gblink-firmware`, upstream 1b49b76) and 3.0.0 (gbagate
`gblink-3.0-wip`, upstream 4-player-combined-refactor 0ffbcd5):
`module/link.*`, `sections/usbSection.*`, `layers/packet/*`.

The adapter takes a seat on the GBA's **Multi-Player (16-bit) link** and
speaks the Pokémon Generation III games' own link layer (pret's
`src/link.c`):

1. **Handshake.** Each child sends `0xB9A0` (`LINK_SLAVE_HANDSHAKE`); the
   parent, once it has seen every child's, sends `0x8FFF`
   (`LINK_MASTER_HANDSHAKE`). Before StartHandshake the adapter sends
   `0xD15E`.
2. **Then, every round:** one checksum word, then 8 command words from each
   player. The checksum is the 16-bit sum of every word of the previous
   round's command, all players' (the first one: `0xB9A0`). The adapter
   sends it and ignores the one it receives.
3. **Timing** (the adapter's, as parent; the game's): about 600 µs between
   words, a round each frame; so 16 bytes each way a frame, about 960
   bytes a second.

The adapter relays whole commands (8 words, 16 bytes):

- **GBA to broker:** each command the GBA sent, in data messages of up to
  3. 2.2.7: 16 bytes each. 3.0: 17 bytes, the seat first.
- **Broker to GBA:** commands the broker sends (2.2.7: 16 bytes; 3.0: 17,
  the seat it plays first) are queued (3.0: 200 deep, dropped when full) and
  played one a round; zeros when the queue is empty.
- **It changes some:** an all-zero command is not sent to the broker; a
  repeated `0xCAFE, 0x0011` (no keys held) is zeroed; `0x5FFF`
  (`LINKCMD_READY_CLOSE_LINK`) from both sides, or `0xCAFE` with the exit
  key code, ends the session.

Setting it up, as the broker does:

| | 2.2.7 | 3.0 |
|---|---|---|
| mode | SetMode `[0x00, 0x01]` | SetMode `[0x00, 0x01]` |
| roles | SetModeSlave `[0x11]`: the adapter is the child, the GBA the parent | SetPlayerSettings `[0x10, 2, 0]`: two players, the GBA in seat 0 (parent) |
| start | StartHandshake `[0x12]` | StartHandshake `[0x12]` |

The broker reads the firmware version first (GetVersion) and picks the
column. The **editor is always the parent**: it clocks the link, so its own
timer sets the pace, and ConnectLink (for a parent adapter) is not needed.

## The editor's protocol on top

Each command is 8 halfwords:

| word | |
|---|---|
| 0 | `0x504B` (`'PK'`): ours. Never 0, `0xCAFE` or `0x5FFF`, which the relay treats specially |
| 1 | type << 8, sequence (8 bits) |
| 2..7 | 12 bytes of payload |

- **Presence:** the editor sends HELLO each round while it looks for the
  broker (on its link menu, not all the time); the broker answers HELLO
  with its version. Only then are Import and Export shown.
- **Reliability:** the link round is checksummed; the relay and the network
  are not lossless (a full queue drops). So stop-and-wait: each DATA
  carries a sequence number and is acknowledged; unacknowledged, it is sent
  again. An END carries the length and a CRC-32 of the whole file; the
  receiver checks both before it uses the file.
- **Export:** the editor sends a `.pk3` (80 bytes, PKHeX's box format) with
  a name; the broker writes it to its folder and acknowledges.
- **Import:** the editor asks for the folder's list; the broker sends names
  a page at a time; the editor asks for one; the broker sends it. The
  editor checks it as it checks any record (checksum, species) before it
  places it, and like every edit it stays in RAM until Write to cartridge.

## How it will be tested

- **Host tests (CI):** the editor's link and protocol cores against a model
  of the relay that drops, duplicates and zeroes commands as above; the
  broker against the same model.
- **End to end (not CI: needs a ROM):** `editor.mb` in mGBA on gbagate's
  simulated Multi-Player cable (`test/gblink_sim/mp_wire.h`, the shim's
  `t_mp_attach`) to gbagate's GB-Link simulator, the broker driving that
  simulator: export a `.pk3` by key presses and have PKHeX read it; import
  one and have PKHeX and Emerald read the save. Both 2.2.7 and 3.0.
- **Hardware:** a separate step: GB-Link and a gbagate board, USB and WiFi.

## Not decided yet

- Whether to send a whole save (128 KB, a couple of minutes at this rate)
  as well as `.pk3` files.
- Whether to use gbagate's faster paths (its own modes) when the broker
  finds a gbagate, beside the common one.
