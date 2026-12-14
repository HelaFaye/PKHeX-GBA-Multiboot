# gba/AGENTS.md

Adds to the repository's root `AGENTS.md` for this subtree: the on-GBA save
editor, C for a multiboot image, separate from the C# PKHeX application.

## Read first
`README.md` (what it does, its layout) and `PROGRESS.md` (progress and
handoff: update it at the end of each session that advances the editor).

## Build and test (verified 2026-12-14)
- `make -C gba test`: host tests of the portable core, with ASan and UBSan:
  - `test_core`: saves, records, edits, growth, ROM tables;
  - `test_flash`: the flash driver on a model of both 128 KB chip families,
    with faults;
  - `test_fields`: the field engine;
  - `test_rtc`: the cartridge clock's driver (`src/rtc.c`) on a model of the
    S-3511A, and each way against pret's own driver (`siirtc.c`, fetched
    pinned into `build/ref` by `test/fetch_siirtc.py`; never committed);
  - `test_xfer` and `test/test_broker.py`: the file-transfer link (`src/xfer.c`)
    and the Python broker (`tools/pk3broker.py`) through models of GB-Link
    2.2.7's and 3.0's relay (`BROKER.md`).
- `make -C gba test ROM=<emerald.gba> SYM=<pokeemerald.sym>`: also checks the
  ROM tables, icons and National Dex table against pret's symbols.
- `make -C gba`: `build/editor.mb`, the multiboot image (arm-none-eabi-gcc;
  at most 256 KB).
- `make -C gba fields-oracle`, `make -C gba sav-oracle`: PKHeX.Core itself
  (`test/oracle`, .NET 10) reads what the editor's core wrote. No ROM is
  needed; CI runs both.
- `make -C gba legal-oracle`: the legality checker (`src/legal.c`) on a
  Pokémon made as the game makes one and on copies broken one way each;
  PKHeX's `LegalityAnalysis` judges the same files. CI runs it.
  - A rule is added only with a case that PKHeX also fails.
  - In the oracle, a record's checksum is `PK3.ChecksumValid`: PKHeX's
    `PK3.Valid` is always true.
- `make -C gba legal-judge ROM=<emerald.gba>`: PKHeX generates up to two
  legal Emerald Pokémon per species; the checker must report no error on
  any. It needs the ROM (learnsets), so it does not run in CI.
- `make -C gba mgba-oracle ROM=<emerald.gba> GBAGATE=<gbagate checkout>`:
  - the exact multiboot image runs in mGBA on a save Emerald writes itself;
  - the edits are made by key presses;
  - the result is checked by the test's own reader, by PKHeX, and by Emerald
    loading it.

  It needs gbagate's mGBA harness built (`test/mgba`, `build/libmgba_shim.so`,
  `build/ref/pokeemerald.sym`), so it does not run in CI.

- `make -C gba broker-e2e ROM=<emerald.gba> GBAGATE=<gbagate checkout> [GBLINK_SIM=<gblink_sim>]`:
  Export and Import by key presses in mGBA, over gbagate's simulated cable
  to its GB-Link simulator (2.2.7 or 3.0, as built), the broker driving it.
  Not in CI (the ROM). Build a 3.0 simulator from a clone, not in another
  session's checkout.

## Rules for this subtree
- **Load time:** `romdata_find` reads the whole ROM. It runs as ARM code in
  IWRAM (`SCAN` in `src/romdata.c`, `.iwram` in `gba/editor.ld`, copied by
  `gba/crt0.s`) and reads one aligned word per step. A new table joins that
  one pass, matched on a distinctive word; the mGBA test reports the load
  time in frames, so check it there.
- **The game's data:** offsets and layouts come from PKHeX.Core's source in
  this repository, or from pret's decompilations, and the file says which.
  Each new editor gets an oracle check (PKHeX reads back what it wrote), and a
  key-press step in the mGBA test.
- **Integrity:**
  - edits stay in RAM until Write to cartridge;
  - `g3_commit` writes only the slot the game did not load, and reads it all
    back;
  - a failure keeps the edits and the old slot.

  Keep it so.
- **Nothing of the game's in the repository or the image:** names, stats and
  sprites (Pokémon and item icons, their palettes) are read from the cartridge
  while the editor runs. Never pack them into `editor.mb`. Never commit a ROM,
  a save made from one, or artwork.
  - `make -C gba no-assets ROM=... SYM=...` checks the image against every
    icon, item icon and icon palette in the ROM;
  - `make test` with a ROM runs it.
- **The cartridge clock** (`src/rtc.c`): mGBA reads it (the host's local
  time) but keeps no write, in 0.10 and in its master; so the mGBA test checks
  the reading and that a write is reported as not read back. That a write
  takes is shown only by `test_rtc` (model and pret's driver) until a cartridge
  has been tried; say so wherever it is claimed.
- **The mGBA test's every-byte check:** a new edit must widen its list of
  edited ranges deliberately, not by loosening the check.
- **Files from or to a computer** (`.pk3` import and export, and anything
  else that needs the host) go through a Python file-transfer broker over the
  link port, after the multiboot image is loaded. The broker supports both
  GBLink and GBAGate. The editor shows such options only when it has found
  the broker connected; never as a dead menu item.
