# PKHeX GBA: a Generation 3 save editor on the GBA itself

A small multiboot program that edits the save of the Pokémon cartridge in the
GBA's slot, on the GBA, with no computer. It reads the save, shows the trainer,
the party and the 14 boxes, makes basic edits, and writes the save back the way
the game does.

It lives beside PKHeX in this repository, and follows PKHeX's reading of the
format (`PKHeX.Core/Saves/SAV3.cs`). It shares no code with PKHeX: PKHeX is C#
on .NET, and this program is C for a 16 MHz ARM7 with 256 KB of RAM.

## Status

- **Done:** the "view, then edit basics" milestone. It runs on Emerald in mGBA,
  tested end to end (below).
- **Not done:**
  - running on a real GBA;
  - the other games, which are untested;
  - the editing listed under "Not yet".
- **The screens** follow PKHeX's layout in its dark mode: a box of icons, the
  party, the SAV tab, and the Pokémon editor's tabs. The icons are the game's
  own, read from the cartridge.

## Using it

1. Build `build/editor.mb` (below), and put it on gbagate's microSD card with
   the other programs it sends.
2. Put the game cartridge in the GBA. Hold **START + SELECT** while turning it
   on, so the BIOS waits for multiboot with the cartridge in. Link it to the
   board, and send **editor.mb** (Send Program). *Not yet tried on a real GBA:*
   every test so far is in emulation.
3. The editor reads the cartridge for about three seconds: the save, and the
   names and base stats it shows, which come from the cartridge itself.
4. **Home**, with PKHeX's tabs, switched with **SELECT**:
   - **Box:** the box as a 6×5 grid of icons. L/R give the next box, and the
     D-pad moves the cursor. The line under the grid names what is under it,
     and A opens it.
   - **START on a Pokémon** (Box or Party) offers Move, Clone and Delete, as
     PKHeX's slot menu does. For Move or Clone, choose where it goes (SELECT
     switches between Box and Party) and press A; B cancels.
   - **Export and Import**, only while the file broker answers over the link
     (`tools/pk3broker.py`, below): Export in that slot menu writes the
     Pokémon to the broker's folder as PKHeX's `.pk3`; START on an empty
     box slot lists the folder's `.pk3` files to Import one. The editor
     looks for the broker when it starts and each time the SAV tab opens.
     - Into the party, a Pokémon gets its party stats (level from EXP, full
       HP, no status).
     - Into a box, its moves' PP are restored, as the game does.
     - The party stays packed, as in the game.
   - **Party:** the six party slots, with icons, levels and HP.
   - **SAV:** the game, trainer, IDs and save slot, and:
     - **Trainer info:** name, gender, TID, SID, money, coins, Battle Points,
       Berry Powder, play time, the registered item, the button mode, and the
       security key. Changing the key re-encrypts the values it hides.
     - **Bag:** the five pouches and the PC, by L/R. Left/Right change the
       item; START switches to its count.
     - **Pokédex:** all 386, by National Dex number. A toggles caught, which
       also marks seen; START toggles seen. Emerald keeps seen in three
       places, and all three are set.
     - **Boxes:** each box's name (A) and wallpaper (Left/Right).
     - **Event flags:** the 2400 flags (A toggles one), and with START the
       256 variables (Left/Right, A held by 16). These are raw, as in PKHeX's
       editor.
     - **Misc** opens a list:
       - **Records:** the 52 game stats the game counts (steps, battles,
         captures...), stored XORed with the security key as Emerald keeps
         them;
       - **Trainer Hill, Blender, words:** the four Trainer Hill best times
         (frames), the Berry Blender's three best RPMs, and the 33 trendy
         words unlocked;
       - **Decorations:** the 150 slots of the decoration case by category,
         each decoration named from the cartridge's own table;
       - **Paintings:** the five contest paintings (species, nickname, OT,
         caption, PID, IDs);
       - **Mystery Gift:** Wonder News (ID, send type, background, title, 10
         lines), the Wonder Card (flag, icon, ID number, type, background,
         stamps, title, subtitle, 4 lines, 2 footers), its stats (wins,
         losses, trades, the 7 stamps) and the record-mixing gift. Fields
         follow pret's layout. A structure's checksum is set again only if
         you edited it. Western saves only for now. Lines of 40 letters
         scroll in the name editor;
       - **e-Reader berry:** every byte of pret's `EnigmaBerry` (name,
         firmness, size, yields, growth hours, flavours, the 18 item-effect
         bytes, hold effect; the description pointers raw). Its checksum is
         set again if you edited anything else; Emerald uses the berry only
         if that checksum holds and the growth hours and max yield are not 0;
       - and the roamer (species, level, HP, PID, IVs, status, contest
       stats, active), the clock's start and running time, the daycare's
       experience counts and egg seed, the swarm (species, map, level, moves,
       chance, days left), and the 11 gift ribbons;
       - **Clock: reset to 0** and **Clock: berry fix**, the two buttons of
       PKHeX's RTC editor. After a new cartridge battery: reset the clock
       here, write the save, then set the cartridge's own clock to the date
       under **Cartridge clock**;
       - **Cartridge clock:** what the cartridge's clock chip reads (and
       whether its power failed), and setting it, as RTCread and FlashGBX
       do: the date and time you enter (the GBA has no other clock to take
       it from), written to the chip with a reset and 24-hour mode, then
       read back. Ruby, Sapphire and Emerald carry the chip.
     - **Daycare:** its two Pokémon, each opened in the Pokémon editor.
     - **Pokéblocks:** the case's 40 blocks: colour, the five flavours, and
       feel. START picks the column.
     - **Mailbox:** the party's 6 mails and the PC's 10, each with its nine
       Easy Chat words, author, IDs, Pokémon and mail type.
     - **Battle Frontier:** a tab a facility (L/R). Every record PKHeX edits
       (streaks, bests, Dome championships, Factory swaps, Pike clears), by
       mode and level class, and the Silver and Gold symbols.
     - **Hall of Fame:** the 50 teams; a team, then a member, opens its
       species, level, nickname, PID and IDs. It lives in sectors 28 and 29,
       apart from the save slots: when the save has been written, a sector
       that changed is rebuilt as the game writes it (data, its checksum at
       0xFF4, the signature) and read back. If it cannot be read, it is
       neither shown nor written.
     - **Write to cartridge** writes every edit after you confirm.
     - **Undo all edits** reads the save again.

     Trainer info, the bag and the event flags are Emerald's layout only, so
     far.

**A Pokémon** opens in the editor: its icon, name, species, level, nature and
held item on top, then PKHeX's tabs, switched with **L/R**:

| tab | rows |
|---|---|
| Main | Level, species, nickname, EXP, held item, nature, PID, ability, friendship, Pokérus, language, egg |
| Met | location, level, game, ball, fateful encounter |
| Stats | IVs, EVs, the six stats (party), contest stats and sheen |
| Moves | each move with its PP and PP Ups |
| OT/Misc | OT name and gender, TID, SID, markings, every ribbon |

- **Left/Right** step a row by 1, and **A held** with Left/Right by 10. **A** on
  a name opens the name editor: Up/Down choose a letter, Left/Right the place,
  SELECT ends the name there, A is done, B cancels.
- **Level** is set as the least experience for it.
- **A move** comes with its base PP, and its PP Ups are cleared. On leaving,
  the moves close up so no empty slot comes before a used one.
- **The stats** follow every edit, as in PKHeX.
- **SELECT** shows **All fields**: every field of the record, raw, in one list.
  Nothing is worked out again there.
- **Legality:** the header says "Rules OK" or how many issues the quick
  rules find. **START** opens the report, which adds a search for the seed
  the PID and IVs came from (Method 1, 2 or 4; a fraction of a second). The
  rules are a subset of PKHeX's legality check, each one tested against
  PKHeX (`make legal-oracle`): checksum, species, EXP, EVs, empty, repeated
  or unknown moves, PP and PP Ups, a second ability the species lacks, ball,
  game, language, met level, held item, contest ribbon counts, Pokérus.
  A move the Pokémon (or what it evolved from) cannot learn by level, TM or
  HM, tutor or egg, read from the cartridge's own tables, is a warning: an
  event Pokémon may have it. In-game trades have fixed PIDs, so they get no
  PID/IV warning.
  - **Eggs** are checked as the game's daycare makes them: no held item,
    Japanese, a hatch counter no higher than the species' egg cycles,
    level 5's EXP, no contest stats, and a Poké Ball (also once hatched).
  - **Wild encounters:** a Pokémon met in Emerald, not an egg, a trade or a
    fateful encounter, must fit a land, water, Rock Smash or fishing slot at
    its met location and level (as itself or what it evolved from), from
    the cartridge's own tables. If not, it is a warning: gifts, static
    encounters (starters, fossils, legendaries), roamers and Feebas are not
    in those tables.

  PKHeX can still fail a Pokémon the checker passes; the report says so.
- **B** keeps the edits and goes back.

Anything can be edited, as in PKHeX: eggs, Japanese Pokémon's names, items
the game would not give, moves known twice. The bottom line warns of each:
- an egg's level and moves mean something else to the game;
- the editor writes names in the Western character set;
- the game would refuse the item, or the moves.

A party Pokémon's level and six stats are worked out again after every edit,
and its HP follows the new maximum as the game does it (`CalculateMonStats`). A
box Pokémon keeps experience only, as in the game.

### Writing

The game keeps two copies of its save, and loads whichever has the higher save
count. The editor writes the copy the game did not load last, with the count one
higher. It then reads back every sector and checks the bytes, the checksums and
the footers. The copy it started from is not touched, and neither are the Hall
of Fame and the other extra sectors (28–31).

If a write fails, the screen says so. The edits stay in the editor, and
**Write to cartridge** tries again. The copy the game loads is still the one
before.

If the GBA loses power while writing, the game finds that copy broken and loads
the one before: the edits are lost, and the save is not.

### The file broker

Export and Import need a computer: `tools/pk3broker.py` (Python 3, standard
library) drives a GB-Link adapter, or a gbagate board as one, in its GBA
link relay mode, and keeps the files in a folder (`BROKER.md`):

```sh
python3 tools/pk3broker.py ~/pk3 --serial /dev/ttyACM0     # USB (CDC)
python3 tools/pk3broker.py ~/pk3 --ws ws://<board address>/gblink
python3 tools/pk3broker.py ~/pk3 --usb                     # needs pyusb
```

Start it, link the GBA to the adapter, then open SAV in the editor (or start
the editor). Tried only in emulation so far.

## What it supports

- **Games:** Ruby, Sapphire, FireRed, LeafGreen and Emerald, found by the
  cartridge's game code. Only English names are shown. Other languages edit the
  same way, but names show as numbers (`#277`), and nicknames are not editable.
- **Save chips:** the 128 KB flash parts these games carry (Sanyo, Macronix).
  Atmel's GBA parts are all 64 KB, which no Generation 3 Pokémon game uses, so
  the editor has no Atmel path. The chip code is tested two ways:
  - mGBA's Sanyo model;
  - `test/test_flash.c`, a host model of both families. It covers command
    sequences, banks, data polling, and slow chips. Its faults are an
    unerased byte, a byte that will not program, a chip that stays busy, and
    an erase that reaches the next sector.
- **Tested:** Emerald, end to end (below).
- **Untested:** the others, which have their own section sizes and party
  offset, built from PKHeX and pret's decompilations.

Not yet:
- a `.sav` on the board's microSD card, without a cartridge (the board would
  serve its sectors over the link);
- species, PID, shininess, OT, ribbons, contest stats, Pokérus;
- moving Pokémon between slots;
- the Pokédex flags, bag, money.
- a look closer to PKHeX's:
  - Pokémon icons, which would be read from the cartridge as the names are;
  - a 6×5 box grid;
  - the editor's tabs (Main, Met, Stats, Moves) as pages.

## Building and testing

```sh
make test                       # the core on the host: 79 checks
make test ROM=emerald.gba SYM=pokeemerald.sym
                                # + the ROM's tables, against pret's symbols (99)
make                            # build/editor.mb (arm-none-eabi-gcc, no devkitPro)
make mgba ROM=emerald.gba GBAGATE=/path/to/gbagate
make mgba-oracle ROM=emerald.gba GBAGATE=/path/to/gbagate
                                # the same, with PKHeX.Core checking the saves (.NET 10)
                                # the editor on a real Emerald save, in mGBA
```

`test/test_core.c` checks the following against saves it builds from nothing:
- **Slots:** the newer one is chosen, and a counter that rolled over is
  handled. A slot with a bad checksum, a missing section or mixed counters is
  passed over, and bytes past a section's size are not checksummed.
- **Writing:**
  - the other slot gets counter + 1, with sector 0 moved on by one sector as
    the game moves it;
  - the old slot and sectors 28–31 are left untouched;
  - the Hall of Fame (sectors 28, 29): an unchanged sector is not written,
    an edited one is written with its checksum and signature and nothing
    else, and a sector that does not read back is caught;
  - a sector that does not read back is caught, and so is a failed write.
- **Records:** all 24 substructure orders, their checksums and every field.
- **Edits:** levels, stats, natures, HP, the IV and EV limits, moves, names.
- **Growth:** experience at every level of every growth rate.

Given the Emerald ROM and pret's symbol file, it also finds the five tables
where pret puts them. It checks every experience value against the ROM's own
tables, too.

`test/mgba/editor_emerald.py` uses gbagate's mGBA harness:
1. Emerald starts a new game. The game's own `ScriptGiveMon` gives eight
   Pokémon, and `TrySavingData` writes the save.
2. The editor takes the GBA over, as it would after multiboot.
3. Key presses only:
   - on the lead: a nickname, ten levels, an item, two moves (one cleared, so
     the moves close up), IVs and EVs;
   - on an egg the game gave: an item (eggs are editable, with a warning);
   - on a box Pokémon: a move;
   - then **Write to cartridge**.
4. The script reads the flash with a reader of its own and checks every edit,
   the untouched slot and the untouched sectors.
5. A fresh Emerald boots that flash and continues. Its party in RAM has the
   edits, and Emerald's own `CalculateMonStats` gives the editor's stats.

## Where things are

| path | what |
|---|---|
| `src/` | the portable core, host-tested: `g3save` (slots, sections, checksums), `mon` (pk3 records), `edit`, `growth`, `g3text` (the character set), `romdata` (the cartridge's tables) |
| `gba/` | the GBA program: `main.c` (screens), `hw.c` (text and keys), `flash.c`, `crt0.s` and `editor.ld` (the multiboot image) |
| `src/xfer.c`, `gba/link.c` | the file-transfer link: the Pokémon games' link layer as parent, the broker's protocol (`BROKER.md`) |
| `tools/pk3broker.py` | the file broker, for a computer |
| `tools/font.txt` | the font, 5×7, drawn for this program. `make font` makes `src/font_data.c`. |
| `test/` | the host tests and the mGBA test |

The multiboot header leaves Nintendo's logo zeroed: the sender fills it from a
ROM you own, as gbagate's board does. `crt0.s`, `editor.ld` and `flash.c` are
adapted from gbagate (GPL-3.0), as each file says. This directory is GPL-3.0,
as is PKHeX.
