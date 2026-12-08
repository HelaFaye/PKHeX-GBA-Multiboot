# The file-transfer broker: design

Status: **built and tested in emulation (2026-12-08)**, not yet on hardware.
Written first as a design from the sources named below; the protocol section
now says what was built.

- the editor: `src/xfer.c` (the link layer and the protocol, portable),
  `gba/link.c` (the link port), `gba/main.c` (Export, Import);
- the broker: `tools/pk3broker.py FOLDER --serial PORT | --ws URL | --usb`.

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

## The editor's protocol on top (as built)

Each command is 8 halfwords, little-endian:

| bytes | |
|---|---|
| 0-1 | `0x504B` (`'PK'`): ours. Never 0, `0xCAFE` or `0x5FFF`, which the relay treats specially |
| 2-3 | sequence (8 bits), type (8 bits; a reply has 0x80 set) |
| 4 | arg (a request's argument; a reply's status) |
| 5 | len: payload bytes used (at most 9) |
| 6-14 | payload |
| 15 | CRC-8 (polynomial 0x07) of bytes 0-14: a flipped bit anywhere is refused |

| type | request | reply |
|---|---|---|
| 1 HELLO | the editor's version | the broker's version, how many files (the list is taken now) |
| 2 NAME | file index; arg: part | 9 letters of its name |
| 3 OPEN | file index | size, CRC-32 |
| 4 READ | offset | up to 9 bytes |
| 5 CREATE | size, CRC-32 | |
| 6 SETNAME | arg: part; 9 letters | |
| 7 WRITE | offset, up to 5 bytes | |
| 8 CLOSE | | the file is kept only if size and CRC-32 match |

Statuses: 0 OK, 1 no such file, 2 out of range, 3 damaged (CRC), 4 not
ready (out of order), 5 could not save.

- **The editor drives:** it sends a request in one round and zeros (which
  the relay drops) until the reply with the same sequence number comes,
  and sends it again after 8 rounds without one (`xfer_t.resend`); a call
  fails after 600 rounds (10 s). B cancels.
- **The broker answers a repeat without doing it twice:** the same type and
  sequence as the last request gets the last reply again. A new link
  (LinkConnected) forgets it.
- **Presence:** the editor looks when it starts and each time Home's SAV
  tab opens: if linked, HELLO; else the handshake (18 words: two whole
  rounds, so an adapter already past its handshake stays in step) and
  HELLO, giving up after 40 rounds. Only while it answers are Export (START
  on a Pokémon) and Import (START on an empty box slot) shown.
- **Export:** PKHeX's `.pk3`: 100 bytes, decrypted, with party stats (as
  PKHeX's Save as .pk3 writes, `WriteDecryptedDataParty`), named species
  and PID. The broker never overwrites: a second file of the same name gets
  ` (2)`; names are cleaned (no paths); written to a `.part` file, then
  renamed.
- **Import:** `.pk3` (and `.3gpkm`) files in the folder, sorted; 80 or 100
  bytes, decrypted or as the game keeps them (told apart by the checksum,
  as PKHeX does). The editor checks it as any record (size, checksum,
  species), asks, and places it in the box; it stays in RAM until Write to
  cartridge.
- **Setting the adapter up:** GetFirmwareInfo (0x0F) gives the version;
  then the column of the table above; StartHandshake again on
  HandshakeReceived, and after LinkReconnecting.

## How it is tested

- **Host tests (CI, `make test`):**
  - `test/test_xfer.c`: the editor's cores against an in-memory relay and
    broker that lose, repeat, corrupt and delay commands; every single-bit
    flip of a command refused.
  - `test/test_broker.py`: the broker against the editor's own `src/xfer.c`
    (built as `build/libxfer.so`) through a model of each firmware's relay
    (2.2.7: 64-byte messages of 4 commands; 3.0: 17-byte rounds with the
    seat), with latency, loss and a 2-deep queue; its rules alone (no
    overwrite, no path in a name, a damaged file not kept, a repeat not done
    twice); the `'GB'` framing; the WebSocket client against a local server.
  - `make fields-oracle`: PKHeX opens each exported record as a file, reads
    every field as set, and would write the same 100 bytes back (but the
    bad-egg flag, which PKHeX clears whenever it sets a checksum).
- **End to end (not CI: needs a ROM, `make broker-e2e`):** `editor.mb` in
  mGBA on gbagate's simulated Multi-Player cable to its GB-Link simulator,
  the broker driving it: by key presses, Export box 1's first Pokémon
  (PKHeX opens the file), Import it into slot 5 and a record as the game
  keeps it into slot 6, Write to cartridge; the save holds both copies byte
  for byte, PKHeX reads it, Emerald loads it. Passed 2026-12-08 on both
  2.2.7 (gbagate `924e93b`) and 3.0.0 (gbagate `38637d1`): an export takes
  about 2 s.
- **Not yet:** hardware (GB-Link and a gbagate board, USB and WiFi); the
  broker's serial and USB transports have run only against the framing
  test, not a device.

## Not decided yet

- Whether to send a whole save (128 KB, a couple of minutes at this rate)
  as well as `.pk3` files.
- Whether to use gbagate's faster paths (its own modes) when the broker
  finds a gbagate, beside the common one.
