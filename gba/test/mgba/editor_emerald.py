"""editor_emerald.py -- the save editor (build/editor.mb) on a real Emerald
cartridge's save, in mGBA, and the edited save loaded by Emerald itself.

    GBAGATE=/path/to/gbagate python3 -I test/mgba/editor_emerald.py \
        <emerald.gba> build/editor.mb [out-dir]

It uses gbagate's mGBA harness (test/mgba/emerald.py, its libmgba_shim and
pret's symbols in build/ref): build them there first.

  1. A new game in Emerald; eight Pokemon given by the game's own
     ScriptGiveMon (six in the party, two in box 1); Emerald writes its save
     (TrySavingData). That save, not one made here, is what the editor gets.
  2. The editor takes the GBA over, as it would after multiboot with the
     cartridge in: a monitor stops Emerald, the image goes to 0x02000000,
     and the GBA jumps to it. Then only key presses: it reads the save and
     the ROM's tables; the party's first Pokemon gets a new nickname, ten
     more levels, IVs, EVs, a move and an item; a box Pokemon gets a move;
     "Write to cartridge" writes the other slot.
  3. The flash is checked here, by a reader of this script's own (not the
     editor's C): the newer slot, the checksums, every edit.
  4. A fresh Emerald boots with that flash, CONTINUE: the game loads the
     edited save, and its party in RAM carries the edits.

The flash is mGBA's, in memory. The test writes it before and after, as
before.sav and after.sav, into out-dir with its screenshots: diagnostic files
for PKHeX (ORACLE) and for looking at, never kept in the repository.
"""
import ctypes
import json
import os
import struct
import subprocess
import sys
import time

GBAGATE = os.environ.get('GBAGATE', '')
sys.path.insert(0, os.path.join(GBAGATE, 'test', 'mgba'))
import emerald as E      # noqa: E402
import union_room as U   # noqa: E402

FREE = E.FREE_EWRAM                      # 0x0203F000: the monitor
MBOX = FREE + 0x800
STATUS = 0x0203EF00                       # the editor's status block (editor.ld)
SIZE = 0x20000
SPECIES = [277, 280, 283, 286, 288, 290, 292, 294]   # internal: Treecko, Torchic, ... (any eight)
# the sixth (party slot 6) is given as an egg, which the test edits too (its held item)

GIVE = '''
typedef void (*fn)(void);
typedef unsigned char (*give_fn)(unsigned short, unsigned char, unsigned short, unsigned, unsigned, unsigned char);
typedef unsigned char (*egg_fn)(unsigned short);
void entry(void) {
%s
    *(volatile unsigned *)(SYM_gMain + 4) = SYM_CB2_Overworld | 1;
}
''' % '\n'.join(('    ((egg_fn)(SYM_ScriptGiveEgg | 1))(%d);' % sp) if k == 5 else
                 ('    ((give_fn)(SYM_ScriptGiveMon | 1))(%d, %d, 0, 0, 0, 0);' % (sp, 5 + k))
                 for k, sp in enumerate(SPECIES))

RECALC = '''
typedef void (*calc_fn)(void *);
void entry(void) {
    ((calc_fn)(SYM_CalculateMonStats | 1))((void *)SYM_gPlayerParty);
    *(volatile unsigned *)(SYM_gMain + 4) = SYM_CB2_Overworld | 1;
}
'''

SAVE = '''
typedef unsigned char (*save_fn)(unsigned char);
void entry(void) {
    *(volatile unsigned *)RESULT = ((save_fn)(SYM_TrySavingData | 1))(0);   /* SAVE_NORMAL */
    *(volatile unsigned *)(SYM_gMain + 4) = SYM_CB2_Overworld | 1;
}
'''

# Emerald's own judgement of the e-Reader berry (pret's IsEnigmaBerryValid:
# its checksum, stage duration and max yield)
BERRY = '''
typedef int (*valid_fn)(void);
void entry(void) {
    *(volatile unsigned *)RESULT = ((valid_fn)(SYM_IsEnigmaBerryValid | 1))();
    *(volatile unsigned *)(SYM_gMain + 4) = SYM_CB2_Overworld | 1;
}
'''


def berry_valid(e):
    res = FREE + 0x700
    e.w32(res, 0xFF)
    e.call_once(BERRY, defines={'RESULT': hex(res)})
    e.run(5)
    return e.r32(res)


# Emerald stopped for good; then a jump to the multiboot entry (ARM, 0x020000C0)
MONITOR = '''
typedef void (*fn)(void);
void entry(void) {
    *(volatile unsigned short *)0x04000208 = 0;                      /* IME */
    for (int k = 0; k < 4; k++) *(volatile unsigned *)(0x040000B8 + 12 * k) = 0;   /* DMA */
    volatile unsigned *mb = (volatile unsigned *)MBOX;
    mb[1] = 1;
    while (!mb[0]) {}
    __asm__ volatile("bx %0" :: "r"(0x020000C0));
}
'''

A, B, START, SELECT, RIGHT, LEFT, UP, DOWN, R, L = E.A, E.B, E.START, E.SELECT, E.RIGHT, E.LEFT, E.UP, E.DOWN, E.R, E.L

fails = 0


def check(what, ok):
    global fails
    print('  %s  %s' % ('ok  ' if ok else 'FAIL', what))
    fails += 0 if ok else 1


# ---- a Generation 3 save, read here independently of the editor's C ------

ORDER = ['GAEM', 'GAME', 'GEAM', 'GEMA', 'GMAE', 'GMEA', 'AGEM', 'AGME', 'AEGM', 'AEMG', 'AMGE', 'AMEG',
         'EGAM', 'EGMA', 'EAGM', 'EAMG', 'EMGA', 'EMAG', 'MGAE', 'MGEA', 'MAGE', 'MAEG', 'MEGA', 'MEAG']
SIZES = [0xF2C, 0xF80, 0xF80, 0xF80, 0xF08] + [0xF80] * 8 + [0x7D0]


def chk(b, n):
    s = sum(struct.unpack('<%dI' % (n // 4), b[:n // 4 * 4])) & 0xFFFFFFFF
    return ((s >> 16) + s) & 0xFFFF


def slots(flash):
    out = []
    for slot in range(2):
        secs, good, counters = {}, True, set()
        for k in range(14):
            s = flash[(slot * 14 + k) * 0x1000:(slot * 14 + k + 1) * 0x1000]
            sid, c, sig, cnt = struct.unpack('<HHII', s[0xFF4:0x1000])
            good &= sig == 0x08012025 and sid < 14 and c == chk(s, SIZES[sid])
            secs[sid] = s[:0xF80]
            counters.add(cnt)
        good &= len(secs) == 14 and len(counters) == 1
        out.append((good, counters.pop() if len(counters) == 1 else None, secs))
    return out


def newest(flash):
    s = slots(flash)
    k = max((i for i in range(2) if s[i][0]), key=lambda i: s[i][1])
    return k, s[k][1], b''.join(s[k][2][i] for i in range(14))


def mon(raw):
    pid, otid = struct.unpack('<II', raw[:8])
    key = pid ^ otid
    dec = b''.join(struct.pack('<I', w ^ key) for w in struct.unpack('<12I', raw[32:80]))
    sub = {c: dec[i * 12:(i + 1) * 12] for i, c in enumerate(ORDER[pid % 24])}
    g, a, e, m = sub['G'], sub['A'], sub['E'], sub['M']
    ivw = struct.unpack('<I', m[4:8])[0]
    out = dict(pid=pid, species=struct.unpack('<H', g[:2])[0], item=struct.unpack('<H', g[2:4])[0],
               exp=struct.unpack('<I', g[4:8])[0], moves=list(struct.unpack('<4H', a[:8])), pp=list(a[8:12]),
               evs=list(e[:6]), ivs=[ivw >> (5 * k) & 31 for k in range(6)], nick=raw[8:18],
               ok=struct.unpack('<H', raw[28:30])[0] == sum(struct.unpack('<24H', dec)) & 0xFFFF,
               friendship=g[9], ball=struct.unpack('<H', m[2:4])[0] >> 11 & 15,
               ribbons=struct.unpack('<I', m[8:12])[0])
    if len(raw) >= 100:
        out['level'] = raw[84]
        out['stats'] = list(struct.unpack('<7H', raw[86:100]))   # HP, max HP, Atk, Def, Spe, SpA, SpD
    return out


def enc(text):
    o = bytearray()
    for ch in text:
        o.append(0xBB + ord(ch) - ord('A') if ch.isupper() else 0xD5 + ord(ch) - ord('a'))
    return bytes(o)


# ---- driving the editor ------------------------------------------------------

SCR_HOME = 8
BOX0 = 5 * 0xF80 + 4                                      # box 1, slot 1, in the sections by id
WALLPAPER0 = 5 * 0xF80 + 4 + 14 * 30 * 80 + 14 * 9      # box 1's wallpaper, in the sections by id


def rtc_status(e):
    v = e.read(STATUS + 56, 16)
    st, st_set = struct.unpack('<ii', v[8:16])
    return {'date': list(v[:7]), 'ok': v[7] == 1, 'status': st, 'set': st_set}


def status(e):
    v = struct.unpack('<IIIiIIIIIIII', e.read(STATUS, 48))
    return dict(zip(('magic', 'screen', 'writes', 'last', 'chip', 'tables', 'field', 'tab', 'cursor', 'box',
                     'etab', 'erow'), v))


# indices in src/fields.c's PK3 table
F_FRIENDSHIP, F_BALL, F_CHAMPION = 7, 18, 61


def key(e, k, n=1):
    for _ in range(n):
        e.press(k, hold=3, after=5)


def savedata(e):
    buf = (ctypes.c_uint8 * SIZE)()
    n = e.lib.t_savedata_get(buf, SIZE)
    return bytes(buf)[:n]


def setup(e):
    e.lib.t_savedata_get.restype = ctypes.c_size_t
    e.lib.t_savedata_get.argtypes = (ctypes.c_void_p, ctypes.c_size_t)
    e.lib.t_savedata_put.argtypes = (ctypes.c_char_p, ctypes.c_size_t)


def main(rom, mb_path, out):
    os.makedirs(out, exist_ok=True)
    print('editor: an Emerald save edited on the GBA, then loaded by Emerald')
    e = E.Emu(rom)
    setup(e)
    U.new_game(e)
    check('a new game reaches the overworld', e.name_of(e.callback2()) == 'CB2_Overworld')
    e.call_once(GIVE)
    e.run(30)
    check('the game gave eight Pokemon (party %d)' % e.r8(e.sym['gPlayerPartyCount']),
          e.r8(e.sym['gPlayerPartyCount']) == 6)
    check('Emerald: a new game\'s e-Reader berry is not valid (IsEnigmaBerryValid: %d)' % berry_valid(e),
          berry_valid(e) == 0)
    res = FREE + 0x700
    e.w32(res, 0xFF)
    e.call_once(SAVE, defines={'RESULT': hex(res)})
    for _ in range(60):                          # mGBA times flash erases: about 3 s of game time
        e.run(15)
        if e.r32(res) != 0xFF:
            break
    check('Emerald wrote its save (TrySavingData: %d)' % e.r32(res), e.r32(res) == 1)
    before = savedata(e)
    slot0, count0, data0 = newest(before)
    party0 = [mon(data0[0xF80 + 0x238 + 100 * k:0xF80 + 0x238 + 100 * (k + 1)]) for k in range(6)]
    p0_ivs = party0[0]['ivs']
    check('its party: the six given first (%s)' % [p['species'] for p in party0],
          [p['species'] for p in party0] == SPECIES[:6])
    box0 = [mon(data0[5 * 0xF80 + 4 + 80 * k:5 * 0xF80 + 4 + 80 * (k + 1)]) for k in range(2)]
    check('box 1: the other two (%s)' % [b['species'] for b in box0], [b['species'] for b in box0] == SPECIES[6:])

    # the editor takes over
    e.w32(MBOX, 0)
    e.w32(MBOX + 4, 0)
    e.call_once(MONITOR, defines={'MBOX': hex(MBOX)})
    for _ in range(10):
        e.run(1)
        if e.r32(MBOX + 4):
            break
    check('Emerald stopped by the monitor', e.r32(MBOX + 4) == 1)
    e.write(0x02000000, open(mb_path, 'rb').read())
    e.w32(STATUS, 0)
    e.w32(MBOX, 1)
    frames = 0
    while frames < 6000:
        e.run(10)
        frames += 10
        if status(e)['magic'] == 0x42474B50:
            break
    st = status(e)
    check('the editor loaded the save in %d frames (flash %04X, %d ROM tables)' % (frames, st['chip'], st['tables']),
          st['magic'] == 0x42474B50 and st['tables'] == 5 and st['chip'] == 0x1362)
    e.run(5)
    e.shot(os.path.join(out, '1-main.png'))

    st = status(e)
    check('Home opens on the Box tab, box %d (screen %d, tab %d)' % (st['box'] + 1, st['screen'], st['tab']),
          st['screen'] == SCR_HOME and st['tab'] == 0)
    e.shot(os.path.join(out, '1-box.png'))
    key(e, SELECT)                               # the Party tab
    check('SELECT: the Party tab', status(e)['tab'] == 1)
    e.shot(os.path.join(out, '2-party.png'))
    key(e, A)                                    # the lead
    check('the editor, Main tab', status(e)['screen'] == 3 and status(e)['etab'] == 0)
    e.shot(os.path.join(out, '3-before.png'))
    key(e, START)                                # the legality report, before any edit
    for _ in range(120):                         # the PID/IV seed search: let it finish
        e.run(5)
        if status(e)['screen'] == 22:
            break
    st = status(e)
    check('START: the legality report (%d found)' % st['erow'], st['screen'] == 22)
    e.shot(os.path.join(out, '3a-legality.png'))
    key(e, B)
    check('... and back to the editor', status(e)['screen'] == 3)
    # Main tab rows: Level, Species, Nickname, EXP, Held item, ...
    key(e, RIGHT, 10)                            # Level + 10
    key(e, DOWN, 2)                              # Nickname
    key(e, A)
    check('the name editor', status(e)['screen'] == 4)
    key(e, SELECT)                               # end at 0: an empty name
    key(e, DOWN)                                 # an empty place goes to the list's end ('/')
    key(e, UP)                                   # ... and one on wraps to 'A'
    key(e, RIGHT)
    key(e, UP, 4)                                # 'D'
    key(e, A)
    key(e, DOWN, 2)                              # Held item
    key(e, RIGHT, 13)                            # item 13 (Potion, ...; the ROM's name)
    key(e, R, 3)                                 # the Moves tab: Move 1, PP 1, PP Ups 1, Move 2, ...
    check('R: the Moves tab', status(e)['etab'] == 3)
    key(e, LEFT)                                 # Move 1 one less: Pound (1) -> 0, an empty slot
    key(e, DOWN, 9)                              # Move 4
    key(e, RIGHT)
    key(e, L)                                    # the Stats tab: IVs, then EVs
    check('L: the Stats tab', status(e)['etab'] == 2)
    key(e, RIGHT, (31 - p0_ivs[0]) % 32)         # IV HP to 31
    key(e, DOWN)
    key(e, LEFT, 3)                              # IV Atk 3 less (wrapping at 0, as its 5 bits do)
    key(e, DOWN, 6)                              # EV Atk
    key(e, A | RIGHT, 25)                        # A held: by ten
    key(e, RIGHT, 5)                             # 255
    key(e, DOWN)                                 # EV Def
    key(e, A | RIGHT, 25)
    key(e, RIGHT, 5)
    e.shot(os.path.join(out, '4-edited.png'))
    # All fields (SELECT): any field, raw, as PKHeX's tabs have them
    key(e, SELECT)
    check('All fields opens', status(e)['screen'] == 7)
    key(e, DOWN, F_FRIENDSHIP)
    check('... at Friendship (field %d)' % status(e)['field'], status(e)['field'] == F_FRIENDSHIP)
    key(e, RIGHT, 5)                             # friendship + 5
    key(e, DOWN, F_BALL - F_FRIENDSHIP)
    key(e, RIGHT)                                # ball + 1
    key(e, DOWN, F_CHAMPION - F_BALL)
    check('... at the Champion ribbon (field %d)' % status(e)['field'], status(e)['field'] == F_CHAMPION)
    key(e, RIGHT)                                # set it
    e.shot(os.path.join(out, '4c-fields.png'))
    key(e, B)                                    # back to the editor
    key(e, B)                                    # back to the Party tab
    key(e, DOWN, 2)
    key(e, RIGHT)                                # slot 6: the egg
    check('the cursor on party slot 6 (%d)' % status(e)['cursor'], status(e)['cursor'] == 5)
    key(e, A)
    check('the egg opens', status(e)['screen'] == 3)
    # eggs are editable (anything is, as in PKHeX); the warning line says so
    warn = ''.join(chr(e.r16(0x0600F800 + (18 * 32 + x) * 2) & 0xFF) for x in range(30))
    check('... with the warning that edits may break it (%r)' % warn.strip(), 'egg' in warn.lower())
    key(e, DOWN, 4)                              # its Held item
    key(e, RIGHT, 4)                             # item 4 (the Poke Ball)
    e.shot(os.path.join(out, '4b-egg.png'))
    key(e, B)                                    # back to the Party tab
    key(e, SELECT, 2)                            # Party -> SAV -> Box
    check('the Box tab', status(e)['tab'] == 0)
    key(e, RIGHT)                                # the second Pokemon in box 1
    e.shot(os.path.join(out, '5-box.png'))
    key(e, A)
    key(e, R, 3)                                 # Moves
    key(e, RIGHT, 2)                             # Move 1 two on
    key(e, B)
    # slot operations, as PKHeX's: START on a Pokemon -> Move, Clone, Delete
    key(e, START)
    check('START opens the slot menu', status(e)['screen'] == 19)
    key(e, RIGHT)                                # Clone
    key(e, A)
    check('... cloning: a slot to put it in', status(e)['screen'] == SCR_HOME and status(e)['etab'] == 2)
    key(e, RIGHT, 4)                             # slot 6, empty
    key(e, A)
    key(e, LEFT, 5)                              # slot 1
    key(e, START)
    key(e, A)                                    # Move
    key(e, DOWN)                                 # slot 7, empty
    key(e, A)
    check('... moved: nothing held', status(e)['etab'] == 0)
    e.shot(os.path.join(out, '5k-moved.png'))
    key(e, SELECT, 2)                            # Box -> Party -> SAV
    check('the SAV tab', status(e)['tab'] == 2)
    e.shot(os.path.join(out, '5b-sav.png'))
    key(e, A)                                    # Trainer info
    check('Trainer info opens', status(e)['screen'] == 9)
    key(e, DOWN, 4)                              # Money
    key(e, RIGHT, 3)                             # + 3
    key(e, DOWN)                                 # Coins
    key(e, A | RIGHT, 2)                         # + 20
    e.shot(os.path.join(out, '5c-trainer.png'))
    key(e, B)
    key(e, DOWN)                                 # Bag
    key(e, A)
    check('the Bag opens, on Items', status(e)['screen'] == 10 and status(e)['etab'] == 0)
    key(e, RIGHT, 13)                            # slot 1: item 13, one of it
    key(e, START)                                # the count
    key(e, RIGHT, 4)                             # 5
    e.shot(os.path.join(out, '5d-bag.png'))
    key(e, B)
    key(e, DOWN)                                 # Pokedex
    key(e, A)
    check('the Pokedex opens', status(e)['screen'] == 11)
    key(e, DOWN, 2)                              # No. 003
    key(e, A)                                    # caught (and so seen)
    e.shot(os.path.join(out, '5e-dex.png'))
    key(e, B)
    key(e, DOWN)                                 # Boxes
    key(e, A)
    check('Boxes opens', status(e)['screen'] == 12)
    key(e, RIGHT)                                # box 1's wallpaper + 1
    key(e, B)
    key(e, DOWN)                                 # Event flags
    key(e, A)
    check('Event flags opens', status(e)['screen'] == 13)
    key(e, DOWN)                                 # flag 1
    key(e, A)                                    # toggled
    key(e, START)                                # the variables
    key(e, DOWN)                                 # 0x4001
    key(e, RIGHT, 5)                             # + 5
    e.shot(os.path.join(out, '5f-events.png'))
    key(e, B)
    key(e, DOWN)                                 # Misc
    key(e, A)
    check('Misc opens its list', status(e)['screen'] == 21)
    key(e, A)                                    # Roamer, clock, swarm
    check('... the roamer, clock, swarm', status(e)['screen'] == 14)
    key(e, DOWN, 2)                              # Roamer level
    key(e, RIGHT)                                # + 1
    key(e, DOWN, 11)                             # Clock start hour
    key(e, RIGHT, 5)                             # + 5: the clock reset below sets it to 0 again
    key(e, DOWN, 4)                              # Clock run hours
    key(e, RIGHT, 3)                             # + 3: likewise
    e.shot(os.path.join(out, '5f1-clock.png'))
    key(e, B)
    key(e, DOWN)                                 # Records
    key(e, A)
    key(e, DOWN, 5)                              # Steps
    key(e, RIGHT, 3)                             # + 3 (stored XORed with the key)
    e.shot(os.path.join(out, '5f2-records.png'))
    key(e, B)
    key(e, DOWN)                                 # Trainer Hill, Blender, words
    key(e, A)
    key(e, DOWN, 7)                              # KTHXBYE
    key(e, RIGHT)                                # unlocked (toggled)
    key(e, B)
    key(e, DOWN)                                 # Decorations
    key(e, A)
    key(e, RIGHT, 2)                             # Desk 1 + 2
    e.shot(os.path.join(out, '5f3-decorations.png'))
    key(e, B)
    key(e, DOWN)                                 # Paintings
    key(e, A)
    key(e, A)                                    # Painting 1
    key(e, DOWN, 3)                              # Caption
    key(e, RIGHT)                                # + 1
    e.shot(os.path.join(out, '5f4-painting.png'))
    key(e, B)
    key(e, B)
    key(e, DOWN)                                 # Mystery Gift
    key(e, A)
    key(e, DOWN, 2)                              # Wonder Card stats
    key(e, A)
    key(e, RIGHT)                                # Wins + 1: its checksum set again
    key(e, B)
    key(e, UP, 2)                                # Wonder News
    key(e, A)
    key(e, DOWN, 3)                              # Title
    key(e, A)                                    # the name editor, 40 letters
    key(e, UP)                                   # the first letter
    key(e, RIGHT, 25)                            # past the window
    key(e, UP)
    e.shot(os.path.join(out, '5f5-news-title.png'))
    key(e, A)                                    # done
    key(e, B)
    key(e, B)
    key(e, DOWN)                                 # e-Reader berry
    key(e, A)
    key(e, DOWN, 3)                              # Max yield
    key(e, RIGHT, 3)                             # + 3
    key(e, DOWN, 4)                              # Stage duration
    key(e, RIGHT, 5)                             # + 5: its checksum set again
    e.shot(os.path.join(out, '5f6-eberry.png'))
    key(e, B)
    key(e, DOWN)                                 # Clock: reset to 0
    key(e, A)
    check('the clock reset asks first', status(e)['screen'] == 5)
    key(e, A)
    key(e, DOWN)                                 # Clock: berry fix
    key(e, A)
    check('... and the berry fix', status(e)['screen'] == 5)
    key(e, A)
    # The cartridge's clock: mGBA's RTC reads the host's local time (and
    # ignores writes: mGBA 0.10 and its master have no RTC write), so the
    # editor's reading must be now, and a write of another year must be
    # reported as not read back
    key(e, DOWN)                                 # Cartridge clock
    key(e, A)
    check('the cartridge clock opens', status(e)['screen'] == 26)
    rtc = rtc_status(e)
    host = time.localtime()
    got = (2000 + rtc['date'][0], *rtc['date'][1:3], rtc['date'][4], rtc['date'][5], rtc['date'][6])
    off = abs(time.mktime(got + (0, 0, -1)) - time.mktime(host)) if rtc['ok'] else None
    check('... the editor reads mGBA\'s clock: %04d-%02d-%02d %02d:%02d:%02d, weekday %d, status %#x; the host: %s (%s s apart)' % (
        got + (rtc['date'][3], rtc['status'], time.strftime('%Y-%m-%d %H:%M:%S %w', host), off)),
        rtc['ok'] and off is not None and off <= 5 and rtc['date'][3] == int(time.strftime('%w', host)) and
        rtc['status'] & 0x40)
    e.shot(os.path.join(out, '5f7-cartridge-clock.png'))
    key(e, RIGHT)                                # the year + 1
    key(e, A)
    check('... setting it asks first', status(e)['screen'] == 5)
    key(e, A)
    e.shot(os.path.join(out, '5f8-cartridge-clock-set.png'))
    check('... mGBA keeps no write: reported as not read back (%d), the year still the host\'s (%d)' % (
        rtc_status(e)['set'], 2000 + rtc_status(e)['date'][0]),
        rtc_status(e)['set'] == -1 and 2000 + rtc_status(e)['date'][0] == time.localtime().tm_year)
    key(e, B)
    key(e, B)
    key(e, DOWN)                                 # Daycare
    key(e, A)
    check('Daycare opens', status(e)['screen'] == 15)
    e.shot(os.path.join(out, '5g-daycare.png'))
    key(e, B)
    key(e, DOWN)                                 # Pokeblocks
    key(e, A)
    check('Pokeblocks opens', status(e)['screen'] == 16)
    key(e, RIGHT, 3)                             # block 1: colour 3
    key(e, START)                                # spicy
    key(e, A | RIGHT)                            # + 10
    e.shot(os.path.join(out, '5h-blocks.png'))
    key(e, B)
    key(e, DOWN)                                 # Mailbox
    key(e, A)
    check('the Mailbox opens', status(e)['screen'] == 17)
    key(e, A)                                    # party mail 1
    key(e, RIGHT)                                # word 1 + 1
    e.shot(os.path.join(out, '5i-mail.png'))
    key(e, B)
    key(e, B)
    key(e, DOWN)                                 # Battle Frontier
    key(e, A)
    check('the Battle Frontier opens, on the Tower', status(e)['screen'] == 18 and status(e)['etab'] == 0)
    key(e, RIGHT, 7)                             # Single Lv50 streak + 7
    e.shot(os.path.join(out, '5j-frontier.png'))
    key(e, B)
    key(e, DOWN)                                 # Hall of Fame
    key(e, A)
    check('the Hall of Fame opens', status(e)['screen'] == 20 and status(e)['etab'] == 0)
    e.shot(os.path.join(out, '5k-hof.png'))
    key(e, A)                                    # team 1
    check('... team 1', status(e)['screen'] == 20 and status(e)['etab'] == 1)
    key(e, A)                                    # member 1: Species
    key(e, RIGHT)                                # species + 1
    key(e, DOWN)                                 # Level
    key(e, RIGHT, 5)                             # + 5
    e.shot(os.path.join(out, '5l-hof-member.png'))
    key(e, B)
    e.shot(os.path.join(out, '5m-hof-team.png'))
    key(e, B)
    key(e, B)
    key(e, DOWN)                                 # Write to cartridge
    key(e, A)
    check('asked to confirm', status(e)['screen'] == 5)
    key(e, A)
    for _ in range(600):
        e.run(5)
        if status(e)['writes'] or status(e)['last']:
            break
    e.run(5)
    e.shot(os.path.join(out, '6-written.png'))
    st = status(e)
    check('written and verified on the GBA (writes %d, result %d)' % (st['writes'], st['last']),
          st['writes'] == 1 and st['last'] == 0)

    after = savedata(e)
    # the saves, for PKHeX: written to the test's output directory, never kept in the repository
    open(os.path.join(out, 'before.sav'), 'wb').write(before)
    open(os.path.join(out, 'after.sav'), 'wb').write(after)
    slot1, count1, data1 = newest(after)
    check('the flash: the other slot (%d -> %d), counter + 1 (%d -> %d), both slots whole' % (
        slot0, slot1, count0, count1), slot1 == slot0 ^ 1 and count1 == count0 + 1 and all(s[0] for s in slots(after)))
    check('... the old slot left as it was',
          after[slot0 * 0xE000:(slot0 + 1) * 0xE000] == before[slot0 * 0xE000:(slot0 + 1) * 0xE000])
    # the Hall of Fame: team 1 member 1's species + 1 and level + 5; sector 28
    # rebuilt as the game writes it, its data otherwise as it was
    def hof(d, k):
        sec = d[0x1C000 + k * 0x1000:0x1C000 + (k + 1) * 0x1000]
        return bytes(0xF80) if all(b in (0, 0xFF) for b in sec) else sec[:0xF80]
    h0, h1 = hof(before, 0), hof(after, 0)
    sl0, sl1 = (struct.unpack('<H', h[8:10])[0] for h in (h0, h1))
    sec = after[0x1C000:0x1D000]
    csum = sum(struct.unpack('<%dI' % (0xF80 // 4), sec[:0xF80])) & 0xFFFFFFFF
    check('Hall of Fame: team 1 member 1 species + 1, level + 5 (%#x -> %#x)' % (sl0, sl1),
          sl1 & 0x1FF == ((sl0 & 0x1FF) + 1) & 0x1FF and sl1 >> 9 == ((sl0 >> 9) + 5) & 0x7F)
    check('... the rest of its data as it was', h1[:8] == h0[:8] and h1[10:] == h0[10:])
    check('... the checksum at 0xFF4, the signature at 0xFF8',
          struct.unpack('<H', sec[0xFF4:0xFF6])[0] == ((csum >> 16) + csum) & 0xFFFF and
          struct.unpack('<I', sec[0xFF8:0xFFC])[0] == 0x08012025)
    check('... sectors 29..31 left as they were', after[0x1D000:] == before[0x1D000:])
    p0, p1 = party0[0], mon(data1[0xF80 + 0x238:0xF80 + 0x238 + 100])
    print('    before: %s' % {k: p0[k] for k in ('species', 'level', 'exp', 'item', 'moves', 'ivs', 'evs', 'stats')})
    print('    after:  %s' % {k: p1[k] for k in ('species', 'level', 'exp', 'item', 'moves', 'ivs', 'evs', 'stats')})
    check('the record\'s checksum is good', p1['ok'])
    check('nickname AD', p1['nick'][:3] == enc('AD') + b'\xff')
    check('level %d -> %d' % (p0['level'], p1['level']), p1['level'] == p0['level'] + 10)
    check('item 13', p1['item'] == 13)
    edited = [p0['moves'][0] - 1, p0['moves'][1], p0['moves'][2], p0['moves'][3] + 1]
    packed = [m for m in edited if m] + [0] * edited.count(0)
    check('moves 1 and 4 changed, then closed up with no gap (%s -> %s)' % (p0['moves'], p1['moves']),
          p1['moves'] == packed and p1['pp'][len([m for m in edited if m]):] == [0] * edited.count(0))
    check('IVs: HP 31, Atk 3 less (mod 32)', p1['ivs'][0] == 31 and p1['ivs'][1] == (p0['ivs'][1] - 3) % 32)
    check('EVs: Atk 255, Def 255, then no more (510 in all)', p1['evs'] == [0, 255, 255, 0, 0, 0])
    check('All fields: friendship +5 (%d -> %d), ball +1 (%d -> %d), the Champion ribbon (%#x -> %#x)' % (
        p0['friendship'], p1['friendship'], p0['ball'], p1['ball'], p0['ribbons'], p1['ribbons']),
        p1['friendship'] == (p0['friendship'] + 5) % 256 and p1['ball'] == (p0['ball'] + 1) % 16 and
        p1['ribbons'] == p0['ribbons'] | 1 << 15)
    check('stats higher for the levels and EVs', all(b > a for a, b in zip(p0['stats'][1:], p1['stats'][1:])))
    others = all(data1[0xF80 + 0x238 + 100 * k:0xF80 + 0x238 + 100 * (k + 1)] ==
                 data0[0xF80 + 0x238 + 100 * k:0xF80 + 0x238 + 100 * (k + 1)] for k in range(1, 5))
    check('party records 2 to 5 untouched', others)
    egg0, egg1 = (mon(d[0xF80 + 0x238 + 500:0xF80 + 0x238 + 600]) for d in (data0, data1))
    raw0, raw1 = (d[0xF80 + 0x238 + 500:0xF80 + 0x238 + 600] for d in (data0, data1))
    check('the egg: item 4, still an egg, checksum good (%d -> %d)' % (egg0['item'], egg1['item']),
          egg1['item'] == 4 and egg1['ok'] and egg1['species'] == egg0['species'] and raw1[19] & 4 == raw0[19] & 4)
    check('... and nothing else of it changed', {k: v for k, v in egg1.items() if k != 'item'} ==
          {k: v for k, v in egg0.items() if k != 'item'} and raw1[:8] == raw0[:8] and raw1[80:] == raw0[80:])
    # Every byte of the 14 sections, outside the three records edited, as it was:
    # the trainer, the bag, the dex, flags, the other Pokemon, box names...
    edited = [(0xF80 + 0x238, 100), (0xF80 + 0x238 + 500, 100), (5 * 0xF80 + 4 + 80, 80),
              (0xF80 + 0x490, 6), (0xF80 + 0x560, 4),          # money and coins; Items slot 1
              (0x28, 1), (0x5C, 1), (0xF80 + 0x988, 1), (0xF80 + 0x3B24, 1),   # No. 003: caught, seen x3
              (WALLPAPER0, 1), (0xF80 + 0x1270, 1), (0xF80 + 0x139C + 2, 2),   # wallpaper, flag 1, var 1
              (0xF80 + 0x31DC + 12, 1), (0xF80 + 0x848, 2),                     # roamer level; block 1
              (0xF80 + 0x2BE0, 2),                                              # party mail 1, word 1
              (0xF80 + 0x159C + 20, 4), (0xF80 + 0x2E20, 1),                    # Steps; trendy word 0
              (0xF80 + 0x2734, 1), (0xF80 + 0x2F90 + 0xA, 1),                   # Desk 1; painting 1 caption
              (0xF80 + 0x353C, 2), (0xF80 + 0x3540, 2),                         # card stats: checksum, wins
              (0xF80 + 0x322C, 2), (0xF80 + 0x322C + 8, 1), (0xF80 + 0x322C + 8 + 25, 1),   # news: checksum, title
              (0xF80 + 0x31F8 + 0xA, 1), (0xF80 + 0x31F8 + 0x14, 1),          # e-Reader berry: max yield,
              (0xF80 + 0x31F8 + 0x30, 4),                                       # stage duration, checksum
              (0xCDC + 4, 2),                                                   # Tower Single Lv50 streak
              (0x98, 5), (0xA0, 5),                                             # the clock: day, h, m, s
              (BOX0, 80), (BOX0 + 5 * 80, 80), (BOX0 + 6 * 80, 80)]             # box 1: slots 1, 6, 7
    s0, s1, s5, s6 = (data1[BOX0 + k * 80:BOX0 + (k + 1) * 80] for k in (0, 1, 5, 6))
    check('Box: slot 6 is a clone of slot 2 (byte for byte)', s5 == s1 and any(s5))
    check('Box: slot 1 moved to slot 7 (byte for byte), slot 1 empty', s6 == data0[BOX0:BOX0 + 80] and not any(s0))
    t0, t1 = (struct.unpack('<H', d[0xCDC + 4:0xCDC + 6])[0] for d in (data0, data1))
    check('Battle Frontier: the Tower\'s Single Lv50 streak + 7 (%d -> %d)' % (t0, t1), t1 == (t0 + 7) & 0xFFFF)
    seckey = struct.unpack('<I', data1[0xAC:0xB0])[0]
    st0, st1 = (struct.unpack('<I', d[0xF80 + 0x159C + 20:0xF80 + 0x159C + 24])[0] ^ seckey for d in (data0, data1))
    check('Records: Steps + 3, through the security key (%d -> %d)' % (st0, st1), st1 == (st0 + 3) & 0xFFFFFFFF)
    check('Trendy word KTHXBYE toggled', (data0[0xF80 + 0x2E20] ^ data1[0xF80 + 0x2E20]) == 1)
    check('Decorations: Desk 1 + 2 (%d -> %d)' % (data0[0xF80 + 0x2734], data1[0xF80 + 0x2734]),
          data1[0xF80 + 0x2734] == (data0[0xF80 + 0x2734] + 2) & 0xFF)
    wx0, wx1 = (struct.unpack('<H', d[0xF80 + 0x3540:0xF80 + 0x3542])[0] for d in (data0, data1))
    check('Mystery Gift: Wonder Card wins + 1 (%d -> %d)' % (wx0, wx1), wx1 == (wx0 + 1) & 0xFFFF)
    n0, n1 = (d[0xF80 + 0x322C + 8:0xF80 + 0x322C + 48] for d in (data0, data1))
    check('Mystery Gift: the news title\'s letters 1 and 26 changed, no other (%s)' % n1.hex(),
          [k for k in range(40) if n0[k] != n1[k]] == [0, 25])
    eb0, eb1 = (d[0xF80 + 0x31F8:0xF80 + 0x31F8 + 0x34] for d in (data0, data1))
    check('e-Reader berry: max yield + 3, stage duration + 5 (%d, %d -> %d, %d)' % (eb0[0xA], eb0[0x14], eb1[0xA], eb1[0x14]),
          eb1[0xA] == (eb0[0xA] + 3) & 0xFF and eb1[0x14] == (eb0[0x14] + 5) & 0xFF)
    check('e-Reader berry: the checksum is the sum of the other bytes (%s)' % eb1[0x30:].hex(),
          struct.unpack('<I', eb1[0x30:0x34])[0] == sum(eb1[:0x30]))
    rtc0, rtc1 = (struct.unpack('<HBBB', d[0x98:0x9D]) + struct.unpack('<HBBB', d[0xA0:0xA5]) for d in (data0, data1))
    check('Clock: reset, then the berry fix: start 0d 0:0:0, running 734d 0:0:0 (%s -> %s)' % (rtc0, rtc1),
          rtc1 == (0, 0, 0, 0, 734, 0, 0, 0))
    check('Paintings: painting 1 caption + 1', data1[0xF80 + 0x2F9A] == (data0[0xF80 + 0x2F9A] + 1) & 0xFF)
    w0, w1 = (struct.unpack('<H', d[0xF80 + 0x2BE0:0xF80 + 0x2BE2])[0] for d in (data0, data1))
    check('Mailbox: party mail 1, word 1 + 1 (%#x -> %#x)' % (w0, w1), w1 == (w0 + 1) & 0xFFFF)
    check('Misc: the roamer\'s level + 1 (%d -> %d)' % (data0[0xF80 + 0x31DC + 12], data1[0xF80 + 0x31DC + 12]),
          data1[0xF80 + 0x31DC + 12] == (data0[0xF80 + 0x31DC + 12] + 1) & 0xFF)
    check('Pokeblocks: block 1 colour 3, spicy 10 (%s)' % list(data1[0xF80 + 0x848:0xF80 + 0x84F]),
          list(data1[0xF80 + 0x848:0xF80 + 0x84A]) == [3, 10])
    def bit(d, o, n):
        return d[o + n // 8] >> (n % 8) & 1
    check('Pokedex: No. 003 caught and seen in all three places (%d %d %d %d)' % (
        bit(data1, 0x28, 2), bit(data1, 0x5C, 2), bit(data1, 0xF80 + 0x988, 2), bit(data1, 0xF80 + 0x3B24, 2)),
        bit(data1, 0x28, 2) and bit(data1, 0x5C, 2) and bit(data1, 0xF80 + 0x988, 2) and bit(data1, 0xF80 + 0x3B24, 2))
    check('Boxes: box 1 wallpaper + 1 (%d -> %d)' % (data0[WALLPAPER0], data1[WALLPAPER0]),
          data1[WALLPAPER0] == (data0[WALLPAPER0] + 1) & 0xFF)
    v0, v1 = (struct.unpack('<H', d[0xF80 + 0x139C + 2:0xF80 + 0x139C + 4])[0] for d in (data0, data1))
    check('Event flags: flag 1 toggled, variable 0x4001 + 5 (%d -> %d)' % (v0, v1),
          bit(data1, 0xF80 + 0x1270, 1) != bit(data0, 0xF80 + 0x1270, 1) and v1 == (v0 + 5) & 0xFFFF)
    key0 = struct.unpack('<I', data1[0xAC:0xB0])[0]
    money1 = struct.unpack('<I', data1[0xF80 + 0x490:0xF80 + 0x494])[0] ^ key0
    money0 = struct.unpack('<I', data0[0xF80 + 0x490:0xF80 + 0x494])[0] ^ key0
    coins1 = (struct.unpack('<H', data1[0xF80 + 0x494:0xF80 + 0x496])[0] ^ key0) & 0xFFFF
    it1, ct1 = struct.unpack('<HH', data1[0xF80 + 0x560:0xF80 + 0x564])
    check('Trainer info: money +3 (%d -> %d), coins 20 (%d)' % (money0, money1, coins1),
          money1 == money0 + 3 and coins1 == 20)
    check('Bag: Items slot 1 holds item 13 x%d (the count kept XORed with the key)' % ((ct1 ^ key0) & 0xFFFF),
          it1 == 13 and (ct1 ^ key0) & 0xFFFF == 5)
    def outside(d):
        b = bytearray(d)
        for o, n in edited:
            b[o:o + n] = bytes(n)
        return bytes(b)
    diff = [i for i, (x, y) in enumerate(zip(outside(data0), outside(data1))) if x != y]
    check('every other byte of the save as it was (%d differ%s)' % (
        len(diff), ', first at section %d + %#x' % (diff[0] // 0xF80, diff[0] % 0xF80) if diff else ''), not diff)
    b1 = mon(data1[5 * 0xF80 + 4 + 80:5 * 0xF80 + 4 + 160])
    check('box 1, second Pokemon: move 1 two on (%d -> %d)' % (box0[1]['moves'][0], b1['moves'][0]),
          b1['ok'] and b1['moves'][0] == box0[1]['moves'][0] + 2)

    # Emerald loads it
    g = E.Emu(rom)
    setup(g)
    check('a fresh Emerald gets the edited flash', g.lib.t_savedata_put(after, len(after)) == 0)
    for i in range(1500):
        if g.name_of(g.callback2()) == 'CB2_Overworld':
            break
        g.press(A if i % 3 else START, hold=3, after=9)
    g.run(120)
    check('CONTINUE reaches the overworld (%s)' % g.name_of(g.callback2()), g.name_of(g.callback2()) == 'CB2_Overworld')
    g.shot(os.path.join(out, '7-emerald.png'))
    lead = mon(g.read(g.sym['gPlayerParty'], 100))
    check('Emerald\'s party in RAM: the edited lead, level %d, nickname, item, IVs, EVs' % lead['level'],
          lead['ok'] and lead['level'] == p1['level'] and lead['nick'] == p1['nick'] and lead['item'] == 13 and
          lead['ivs'] == p1['ivs'] and lead['evs'] == p1['evs'] and lead['moves'] == p1['moves'] and
          lead['friendship'] == p1['friendship'] and lead['ball'] == p1['ball'] and lead['ribbons'] == p1['ribbons'])
    egg = mon(g.read(g.sym['gPlayerParty'] + 500, 100))
    check('Emerald\'s party in RAM: the egg, holding item 4', egg['ok'] and egg['item'] == 4 and egg['species'] == egg1['species'])
    check('Emerald accepts the edited e-Reader berry (IsEnigmaBerryValid: %d)' % berry_valid(g), berry_valid(g) == 1)
    g.call_once(RECALC)
    g.run(5)
    game = mon(g.read(g.sym['gPlayerParty'], 100))
    check('Emerald\'s own CalculateMonStats gives the editor\'s stats (%s)' % game['stats'],
          game['stats'] == p1['stats'] and game['level'] == p1['level'])
    oracle = os.environ.get('ORACLE')
    if oracle:
        pk = {}
        for name in ('before', 'after'):
            r = subprocess.run(oracle.split() + ['dump', os.path.join(out, name + '.sav')], capture_output=True, text=True)
            pk[name] = json.loads(r.stdout) if r.returncode == 0 else None
        check('PKHeX opens both saves (%s)' % (pk['after'] or {}).get('game'), pk['before'] and pk['after'])
        if pk['after']:
            a, b = pk['after'], pk['before']
            lead = a['party'][0]
            check('PKHeX: every checksum good', a['checksums_ok'])
            check('PKHeX: the clock as reset and berry-fixed (%s -> %s)' % (b['emerald']['clock'], a['emerald']['clock']),
                  a['emerald']['clock'] == [0, 0, 0, 0, 734, 0, 0, 0])
            check('PKHeX: the lead as edited (nickname %r, level %d, item %d, moves %s, IVs %s, EVs %s)' % (
                lead['nickname'], lead['level'], lead['item'], lead['moves'], lead['ivs'], lead['evs']),
                lead['nickname'] == 'AD' and lead['level'] == p1['level'] and lead['item'] == 13 and
                lead['moves'] == p1['moves'] and lead['ivs'] == p1['ivs'] and lead['evs'] == p1['evs'] and
                lead['stats'] == [p1['stats'][1]] + p1['stats'][2:] and lead['checksum_ok'])
            check('PKHeX: the All fields edits (friendship %d, ball %d, ribbons %d)' % (
                lead['friendship'], lead['ball'], lead['ribbon_count']),
                lead['friendship'] == p1['friendship'] and lead['ball'] == p1['ball'] and
                lead['ribbon_count'] == b['party'][0]['ribbon_count'] + 1)
            check('PKHeX: party members 2 to 5 unchanged', a['party'][1:5] == b['party'][1:5])
            ea, eb = a['party'][5], b['party'][5]
            check('PKHeX: the egg holds item 4, and is otherwise as it was (legal: %s)' % ea['legal'],
                  ea['item'] == 4 and ea['egg'] and {k: v for k, v in ea.items() if k not in ('item', 'legal')} ==
                  {k: v for k, v in eb.items() if k not in ('item', 'legal')})
            same = [k for k in ('box_names', 'current_box', 'game') if a[k] == b[k]]
            check('PKHeX: box names, the current box: unchanged (%d of 3)' % len(same), len(same) == 3)
            check('PKHeX: the dex is as before plus No. 003, seen and caught',
                  a['dex_caught'] == sorted(set(b['dex_caught']) | {3}) and a['dex_seen'] == sorted(set(b['dex_seen']) | {3}))
            check('PKHeX: box 1\'s wallpaper one on, the others as they were',
                  a['box_wallpapers'][0] == b['box_wallpapers'][0] + 1 and a['box_wallpapers'][1:] == b['box_wallpapers'][1:])
            check('PKHeX: the roamer\'s level + 1, the first Pokeblock colour 3 spicy 10, the rest as they were',
                  a['emerald']['roamer']['level'] == b['emerald']['roamer']['level'] + 1 and
                  a['emerald']['pokeblocks'][0][:2] == [3, 10] and a['emerald']['pokeblocks'][1:] == b['emerald']['pokeblocks'][1:])
            ea_, eb_ = a['emerald'], b['emerald']
            check('PKHeX: Steps + 3, every other game stat as it was',
                  ea_['records'][5] == eb_['records'][5] + 3 and ea_['records'][:5] == eb_['records'][:5] and
                  ea_['records'][6:] == eb_['records'][6:])
            check('PKHeX: KTHXBYE toggled, Desk 1 + 2, painting 1 caption + 1, the rest as it was',
                  set(ea_['trendy']) ^ set(eb_['trendy']) == {0} and
                  ea_['decorations'][0] == eb_['decorations'][0] + 2 and ea_['decorations'][1:] == eb_['decorations'][1:] and
                  ea_['paintings'][0]['caption'] == eb_['paintings'][0]['caption'] + 1 and
                  ea_['paintings'][1:] == eb_['paintings'][1:] and
                  ea_['trainer_hill'] == eb_['trainer_hill'] and ea_['blender_rpm'] == eb_['blender_rpm'])
            check('PKHeX: Wonder Card wins + 1, the news title as edited, both checksums good',
                  ea_['wonder_card_extra']['ok'] and ea_['wonder_news']['ok'] and
                  ea_['wonder_card_extra']['wins'] == eb_['wonder_card_extra']['wins'] + 1 and
                  ea_['wonder_news']['raw'][8:48] == list(n1))
            ha, hb = a['emerald']['hof'], b['emerald']['hof']
            check('PKHeX: the Hall of Fame: team 1 member 1 as edited, the rest as it was (%s)' % ha[:1],
                  ha and ha[0]['at'][:2] == [0, 0] and ha[0]['at'][3] == (hb[0]['at'][3] + 5 if hb and hb[0]['at'][:2] == [0, 0] else 5)
                  and [x for x in ha if x['at'][:2] != [0, 0]] == [x for x in hb if x['at'][:2] != [0, 0]])
            fra, frb = a['emerald']['frontier'], b['emerald']['frontier']
            check('PKHeX: the Tower\'s Single Lv50 streak + 7, every other Frontier record as it was',
                  fra[0][:4] == [0, 0, 0, 1] and fra[0][4] == frb[0][4] + 7 and fra[1:] == frb[1:])
            ma, mb_ = a['emerald']['mail'], b['emerald']['mail']
            check('PKHeX: party mail 1, word 1 + 1; every other mail as it was',
                  ma[0]['words'][0] == (mb_[0]['words'][0] + 1) & 0xFFFF and ma[0]['words'][1:] == mb_[0]['words'][1:] and
                  ma[1:] == mb_[1:])
            fa, fb = set(a['emerald']['flags_set']), set(b['emerald']['flags_set'])
            va, vb = dict(map(tuple, a['emerald']['vars_set'])), dict(map(tuple, b['emerald']['vars_set']))
            check('PKHeX: event flag 1 toggled, variable 1 + 5, nothing else',
                  fa ^ fb == {1} and va.get(1, 0) == vb.get(1, 0) + 5 and
                  {k: v for k, v in va.items() if k != 1} == {k: v for k, v in vb.items() if k != 1})
            ta, tb = dict(a['trainer']), dict(b['trainer'])
            money_ok = ta.pop('money') == tb.pop('money') + 3
            coins_ok = ta.pop('coins') == 20
            tb.pop('coins')
            check('PKHeX: money +3 and coins 20, the rest of the trainer unchanged', money_ok and coins_ok and ta == tb)
            pa = {p['type']: p['items'] for p in a['pouches']}
            pb = {p['type']: p['items'] for p in b['pouches']}
            check('PKHeX: Items holds item 13 x5 first; every other pouch unchanged (%s)' % pa['Items'][:2],
                  pa['Items'][0] == [13, 5] and all(pa[t] == pb[t] for t in pa if t != 'Items'))
            check('PKHeX: all %d box slots read, empty ones too' % len(a['boxes']), len(a['boxes']) == 420)
            moved = [x for x, y in zip(a['boxes'], b['boxes']) if x != y]
            check('PKHeX: in the boxes only slots 1, 2, 6 and 7 of box 1 changed (%s)' % sorted(
                (x['box'], x['slot'] + 1) for x in moved),
                sorted((x['box'], x['slot']) for x in moved) == [(0, 0), (0, 1), (0, 5), (0, 6)])
            bx = {(x['box'], x['slot']): x['mon'] for x in a['boxes']}
            by = {(x['box'], x['slot']): x['mon'] for x in b['boxes']}
            check('PKHeX: box slot 6 the same Pokemon as slot 2, slot 7 the one from slot 1, slot 1 empty',
                  bx[(0, 5)] == bx[(0, 1)] and bx[(0, 6)] == by[(0, 0)] and bx[(0, 0)]['species'] == 0)
    print('editor: %s' % ('all checks passed' if not fails else '%d FAILED' % fails))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else 'build/editor-shots'))
