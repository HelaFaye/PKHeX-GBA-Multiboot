# gba/: progress and handoff

The record of the on-GBA save editor's work: what is done, how it was
checked, what is not verified, and what is next. Newest first. Read
`README.md` (what the editor is and does) and `AGENTS.md` (how to build and
test it) with it; `BROKER.md` is the file-transfer design.

## 2026-12-14: the clock's Reset and Berry fix (the owner's RTC question)

The owner asked whether the port can do the first half of the usual fix after
a new cartridge battery: reset the RTC in PKHeX, then set the cartridge's
clock to the date with RTCread (or FlashGBX). PKHeX's Gen 3 RTC editor
(`PKHeX.WinForms/.../SAV_RTC3.cs`) has two buttons. **Reset** sets
`ClockInitial` and `ClockElapsed` (SaveBlock2 + 0x98 and + 0xA0, `RTC3`) to
day, hour, minute and second 0. **Berry Fix** makes the elapsed days at least
2 * 366 + 2. The port had the eight values as fields under Misc (since
f2c88a6), so a reset meant setting eight fields to 0 by hand, and it had no
berry fix.

- **Done (this commit):** `sav3_clock_reset` and `sav3_clock_berry_fix` in
  `src/sav3.c`, and two Misc items, *Clock: reset to 0* and *Clock: berry
  fix*, each asking first. Event flag 2242, *Reset RTC Enabled* (the game's
  own reset, B + SELECT + Left on the title screen), was already reachable in
  the Event flags screen.
- **Checked:** `make -C gba sav-oracle`: test_sav 45 checks, up from 40, all
  pass. Reset sets all eight values to 0 and leaves RTC3's spare bytes and
  the bytes around it alone. Berry fix turns 365 days into 734, keeps the
  hours, and leaves 1000 at 1000. PKHeX still reads every value as set.
  Four mutations each fail a check: resetting seven fields, always setting
  734, using the hours field for the days, and the table shifted by one.
  `make -C gba test` all pass; `make -C gba` builds editor.mb (61620 bytes).
- **Checked in mGBA** (`make -C gba mgba-oracle ROM=<Emerald> GBAGATE=<gbagate>`,
  the owner's Emerald, sha1 f3ae0881): all 113 checks pass. The test now raises
  the clock's start hour by 5 and its running hours by 3 by key presses, then
  picks both new items (each asks first). The flash holds a start time of
  0d 0:0:0 and a running time of 734d 0:0:0, with every other byte as it was.
  PKHeX reads the same, and Emerald continues from that save. Mutation: if
  the test answers "no" to the reset, the two clock checks fail and show the
  5 and 3 left in the save.
- **Then (the owner said yes): the cartridge's own clock.** Misc's last item,
  *Cartridge clock*, does what RTCread does. `src/rtc.c` drives the Seiko
  S-3511A through the GPIO port (0x080000C4 data, C6 direction, C8 read
  enable), with pret/pokeemerald's `siirtc.c` as the reference for the protocol
  and pin sequences. The screen shows the chip's date and time, and warns
  when its power-failure flag is set. The date and time are entered by hand;
  the GBA has nothing else to take them from. A write is a reset (which
  clears the flag), 24-hour mode, then the date with the day of the week
  worked out, then a read back that must match.
  - `test_rtc`, 19 checks, runs in `make test`. It uses a model of the chip,
    and pret's driver at 6794a61, fetched into `build/ref` by
    `test/fetch_siirtc.py` and never committed. It checks dates, weekdays and
    leap years. The editor's write lands in the chip as BCD, with the flag
    cleared and 24-hour mode set. pret's `SiiRtcGetDateTime`,
    `SiiRtcGetStatus` and `SiiRtcProbe` accept what the editor wrote. The
    editor reads what pret's `SiiRtcSetDateTime` wrote. No impossible date
    is written, and no chip reads as no date.
  - Mutations, each failing `test_rtc`: command LSB first; data MSB first;
    read MSB first; no reset; weekday off by one; the PM flag kept on the
    hour; reads not enabled; 12-hour mode. With no date check, the sanitizers
    stop the test. The first model let a status write clear the flag, and
    "no reset" passed. The flag is read-only; pret resets the chip when it
    finds it, so now only a reset clears it.
  - mGBA (`mgba-oracle` with the owner's Emerald): 117 checks pass. The
    editor reads mGBA's clock as the host's local time, 0 s apart, with the
    right weekday and 24-hour mode. mGBA keeps no clock write (0.10.2, and
    its master's `src/gba/cart/gpio.c` checked today), so a write of the next
    year is reported on screen as not read back, and the test checks that.
  - **Not verified:** a write taking effect on a real chip. Only the model
    and pret's driver show it. Try it on a cartridge (it changes that
    cartridge's clock, nothing in its save), and check the date in-game and
    with RTCread or FlashGBX.

## 2026-12-07: the full PKHeX port, under way

**Branch** `gba-editor` of HelaFaye/pkhex-gba-multiboot. **Head before this update**
`551a822`; the editor's commits since the last entry are listed below.
`master` is PKHeX as upstream has it; this branch merges kwsch/master in from
time to time (the owner does), and `gba/` is a downstream addition, not
proposed upstream.

### Done (each with its commit)

| commit | what |
|---|---|
| 8d72a74 | `src/fields.c`: the field engine; every PK3 field of PKHeX's editor tabs (84), offsets from PKHeX.Core's PK3.cs |
| f636cec | **All fields** on the GBA (SELECT on a Pokémon) |
| 5818526 | Pokémon and item icons read from the cartridge (`romdata`), LZ77 |
| 1d5b6db | PKHeX's layout in dark mode: Home tabs (Box grid, Party, SAV); the editor's Main/Met/Stats/Moves/OT tabs |
| 774b8fb, 3f6abd8 | `src/sav3.c`: trainer info and the bag (Emerald), the security key; their screens |
| a180b19, 279d0a3 | Pokédex (National Dex, seen in all three places), box names and wallpapers, event flags and variables; their screens |
| f2c88a6 | the roamer, the clock, the daycare (its two Pokémon in the editor, EXP, seed), the Pokéblock case; their screens |
| 34b7f4a | `test/no_assets.py`: no sprite of the ROM's may be packed into the image (sprites are read from the cartridge at run time) |
| 3355f60 | mail (16), the swarm, gift ribbons; the Mailbox screen |
| 3bfcb72 | the Battle Frontier: all 66 records (PKHeX's offset rules) and the 14 symbols; its screen |
| e420b4f, c9dd291, b98fe56 | **`.pk3` Export and Import over the link**, through the Python broker (`tools/pk3broker.py`, `BROKER.md`), shown only while a broker answers (the owner's rule). GB-Link 2.2.7 and 3.0, by `GetFirmwareInfo`; USB CDC, gbagate's WebSocket, the vendor interface. Exports are PKHeX's own `.pk3` (100 bytes, decrypted, party stats): PKHeX opens all 83 field records exported and would write them back byte for byte. End to end in mGBA on gbagate's simulated cable and GB-Link simulator, both versions: export by key presses, PKHeX opens the file; import it and a game-format record; the save holds both byte for byte, PKHeX and Emerald read it |
| b595011 | legality: egg rules (pret's `SetInitialEggData`: no item, Japanese, hatch counter ≤ the species' egg cycles, level 5's EXP, no contest stats, a Poké Ball, also once hatched), each failed by PKHeX too; the wild-encounter warning from the cartridge's tables (pret's `gWildMonHeaders`; `gMapGroups` for a map's region map section, the met location). PKHeX's 606 legal Emerald Pokémon: no error; 39 warned, every one a gift or static encounter (starters, fossils, Castform, Beldum, Kecleon, Electrode, Sudowoodo, legendaries, roamers) or Feebas. Found on the way: PKHeX takes an egg whose PID and IVs correlate as Method 1 for a wild Pokémon, and fails it |
| 584b26f | the e-Reader berry (Misc): pret's `EnigmaBerry` at SaveBlock1 + 0x31F8 (PKHeX's offset), all its fields; its checksum (pret's `GetEnigmaBerryChecksum`, the byte sum) set again only if it was edited. Checked by Emerald itself in mGBA: `IsEnigmaBerryValid` is 0 on a new game and 1 after the editor's key presses |
| 590a129 | the learnset rule: level-up, TM/HM, tutor and egg moves and the evolution table read from the cartridge (`romdata`, pret's tables found by Bulbasaur's entries), a move none of them gives the Pokémon or its pre-evolutions is a warning; no PID/IV warning for in-game trades (met location 254: fixed PIDs). `romdata_find` is now one pass, one word read per step, run as ARM code from IWRAM (`.iwram` in `editor.ld`, copied by `crt0.s`): loading takes 1100 frames in mGBA (about 18 s), from 2450 before (and 4580 with the learnset search added as three byte-wise passes). `make legal-judge ROM=...`: PKHeX's encounter generator makes up to two legal Emerald Pokémon per species and the checker must report no error on any |
| 6a7664f | the legality checker (`src/legal.c`): 19 rules, each failed by PKHeX too (`make legal-oracle`, in CI); the editor's header and START report. The oracle's record checksum is now `PK3.ChecksumValid` (`PK3.Valid` is always true, so the earlier record-checksum checks tested nothing; they pass with the real one) |
| 7de810f | decoration names read from the cartridge (`romdata`: pret's gDecorations, found by its first two entries) |
| ef54dec | Mystery Gift: Wonder News, the Wonder Card, its stats, the record-mixing gift (pret's fields; PKHeX's checksums, set again only for an edited structure); the name editor takes 40-letter lines |
| 7dc664c | Misc becomes a list: game stats (52, keyed), Trainer Hill times, Blender RPMs, trendy words, decorations (150), paintings (5); `sav3_set_key` now re-keys the 64 game stats as the game does (before, a new key would have changed them) |
| 3a489de | the Hall of Fame: `g3_hof_load`/`g3_hof_commit` (sectors 28, 29), its fields (`sav3_hof_member`), its screens; written after the save, only a sector that changed |
| 7bb600d | `src/slots.c`: move, clone and delete between boxes, the party and the daycare, with PKHeX's format changes; START's slot menu |

Earlier, from the audits: 163f4b0 (save integrity), 14da2e1 (flash driver
tests), ecf1ef4 (the oracle's Makefile rule).

### How it was checked (observed results)

Run in this session's Linux container. GCC 13 (host),
arm-none-eabi-gcc (Ubuntu's), .NET SDK 10.0.115 (Ubuntu's `dotnet-sdk-10.0`),
mGBA built by gbagate's harness:

| command | result |
|---|---|
| `make -C gba test` | test_core 89 checks, test_flash 102, test_fields 164, test_legal 41, test_sav 40: all pass |
| `make -C gba test ROM=<Emerald> SYM=<pokeemerald.sym>` | test_core 133 checks: all pass (ROM tables, icons, National Dex table, experience tables, learnsets: Zigzagoon, Linoone, Bulbasaur, Venusaur, Smeargle; wild slots: Route 101, Petalburg's fishing) |
| `make -C gba fields-oracle` | 83 PK3 fields read by PKHeX as set |
| `make -C gba legal-oracle` | 35 records: a wild Zigzagoon built as Emerald makes one (Method 1), a Zigzagoon egg as the daycare makes one, and one hatched are legal to PKHeX and to the checker; each of 32 copies broken one way (with Hydro Pump; with Headbutt at level 3; eggs: item, language, hatch counter, level, contest stats, ball; met in Petalburg) is failed by both. Also with `ROM=` (the cartridge's tables): all agree |
| `make -C gba legal-judge ROM=<Emerald>` | 606 Pokémon PKHeX's encounter generator made and found legal: no error reported; 39 "no wild slot" warnings, all gifts, static encounters or Feebas (each looked at). Before the trade exception, 8 got the PID/IV warning, all met at location 254 (the Meowth, Horsea and Seedot trades and their evolutions) |
| `make -C gba sav-oracle` | 42 values (with 7 slot-operation checks: stats equal PKHeX's own calculation, HP, mail, PP) and 6 pouches: trainer, dex, boxes, events, roamer, clock, daycare, Pokéblocks, swarm, gift ribbons, mail, all 66 Frontier records and 14 symbols, three Hall of Fame members (in both sectors), the 52 game stats (set, then a new key and back), Trainer Hill, Blender, trendy words, decorations, a painting, the four Mystery Gift structures (PKHeX finds each checksum good) and the e-Reader berry (PKHeX reads its name; its other bytes and checksum from the raw block) read by PKHeX as set, every checksum good |
| `make -C gba no-assets ROM=... SYM=...` | 10759 pieces of the ROM's artwork; none in the 56872-byte image (a planted icon is caught) |
| `make -C gba mgba-oracle ROM=<Emerald> GBAGATE=<gbagate>` | all checks pass (109; the editor loads in 1130 frames; the legality report on the lead, which the test gives by the game's own `ScriptGiveMon`, has one warning, no wild slot, as it should): Emerald writes a save; the editor makes every kind of edit above by key presses and writes it; the flash is checked by the test's own reader (every other byte unchanged) and by PKHeX; a fresh Emerald continues from it with the edits. The Misc steps edit Steps (through the key), a trendy word, Desk 1, a painting's caption, the Wonder Card's wins and two letters of the Wonder News title (past the 20-letter window), and the e-Reader berry's max yield and growth hours (Emerald's own `IsEnigmaBerryValid` then accepts it, where it rejected the new game's); PKHeX finds both Mystery Gift checksums good; the Hall of Fame step edits team 1's first member: sector 28 is rebuilt (checksum, signature), its other data and sectors 29–31 unchanged, PKHeX reads it and finds every checksum good |
| CI (`.github/workflows/gba.yml`) | success on 1d5b6db, 4417791, 774b8fb, 3f6abd8, a180b19, 279d0a3 (run 47922509700), 1eba204 (run 47922663382); ffc14c9, 3a489de (the Hall of Fame); later heads: see the Actions tab |

CI runs `make test`, the multiboot build, `fields-oracle` and `sav-oracle`.
The mGBA test is not in CI: it needs a ROM, which is never committed, and
gbagate's mGBA harness.

### Found in PKHeX (not reported upstream)

pret's `include/global.h` (pokeemerald master, fetched 2026-12-08:
`struct WonderCard`, `WONDER_CARD_TEXT_LENGTH 40`) puts a Western Wonder
Card's subtitle at 0x36 and its ID number in 32 bits. PKHeX.Core's
`WonderCard3` reads `Subtitle` at 0x20 (the Japanese place) on every save,
and its `Count` getter reads 16 bits while its setter writes 32. Both would
be fixes to existing PKHeX functionality, so they may be candidates for a
PR to kwsch/PKHeX, but only if the owner asks for one.

### Not verified

- **Hardware:** nothing has run on a real GBA, and nothing has been sent by a
  real gbagate board.
- **Other games:** Ruby, Sapphire, FireRed and LeafGreen are untested, with
  no ROM here. Trainer info, the bag and the event flags have Emerald's
  layout only, and say so on other games.
- **The editor and PKHeX:** where they agree, it is checked only through the
  oracle for the fields listed. The legality checker covers 25 of PKHeX's
  rules, and the learnsets and Emerald's wild slots as warnings; it does not
  know static encounters or gifts. The six Pokémon the mGBA test's script
  gives are failed by PKHeX (no encounter matches where they were given);
  the checker warns about them (no wild slot), as expected.

### Next, in order

1. The rest of PKHeX's Gen 3 editors, each with an oracle check:
   - Mystery Gift on Japanese saves (shorter structures);
2. The file broker on hardware: GB-Link and a gbagate board, USB and WiFi
   (only emulated so far: `BROKER.md`, "How it is tested"). Then, if
   wanted: whole saves over it (128 KB: minutes at about 50 bytes a second
   of payload), and gbagate's faster paths.
3. The legality checker's next rules, each with a case PKHeX fails: the
   static encounters and gifts (the warnings above), egg moves on eggs (an
   egg knows every level-up move to level 5), Ruby/Sapphire and
   FireRed/LeafGreen wild tables. (Learnsets, eggs and Emerald's wild slots
   are done.) It runs on the GBA and needs nothing over the link.
4. Loading still takes about 19 s in mGBA, all of it the ROM scan (30
   frames without it). Not measured on hardware. Next to try: a cheaper first
   test per word, or finding tables through pointers in known code.
5. Planned, not to start yet: secret bases (with controls made for the GBA),
   and planted berries.
6. Ruby/Sapphire and FireRed/LeafGreen layouts, when saves to test them on
   are available.
