"""broker_e2e.py -- Export and Import end to end: the editor (build/editor.mb)
on an Emerald cartridge in mGBA, on gbagate's simulated Multi-Player cable
(test/gblink_sim/mp_wire.h) to its GB-Link simulator, which
tools/pk3broker.py drives as it drives a real adapter (BROKER.md).

    GBAGATE=<gbagate checkout, built> [GBLINK_SIM=<gblink_sim>] [ORACLE=...] \\
        python3 -I test/mgba/broker_e2e.py <emerald.gba> build/editor.mb [out-dir]

GBLINK_SIM picks the firmware: a simulator built from gbagate's 2.2.7 tree
or its 3.0 one (the broker asks the version and sets the relay up for it).
Not CI: it needs the ROM.

By key presses, as a player would: the editor finds the broker as it
starts; Export the first Pokemon of box 1 (a file in the folder, which
PKHeX opens); Import that file into box 1 slot 5 and a record kept as the
game keeps it (encrypted, 80 bytes) into slot 6; Write to cartridge. Then
the save holds both copies byte for byte, PKHeX reads it, and Emerald
loads it.
"""
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, '..', '..', 'tools'))
import editor_emerald as T   # noqa: E402  (GBAGATE's emerald.py and union_room.py)
import pk3broker as B        # noqa: E402

sys.path.insert(0, os.path.join(T.GBAGATE, 'test', 'gblink_sim'))
from simdrv import Sim       # noqa: E402

E, U = T.E, T.U
A, START, SELECT, RIGHT, DOWN = T.A, T.START, T.SELECT, T.RIGHT, T.DOWN
SCR_HOME, SCR_CONFIRM, SCR_LINK, SCR_IMPORT = 8, 5, 23, 24
check = T.check


def status(e):
    v = struct.unpack('<IIIiIIIIIIIIIi', e.read(T.STATUS, 56))
    return dict(zip(('magic', 'screen', 'writes', 'last', 'chip', 'tables', 'field', 'tab', 'cursor', 'box',
                     'etab', 'erow', 'broker', 'last_xfer'), v))


class SimTransport:
    """gblink_sim as the broker's transport: its USB vendor interface."""

    def __init__(self, sim):
        self.s = sim
        self.on_status = lambda w: None
        self.on_data = lambda d: None

    def start(self):
        threading.Thread(target=self._pump, daemon=True).start()

    def _pump(self):
        ns = nd = 0
        while True:
            with self.s.cv:
                while len(self.s.status) == ns and len(self.s.data) == nd:
                    self.s.cv.wait(0.5)
                st, da = self.s.status[ns:], self.s.data[nd:]
                ns, nd = ns + len(st), nd + len(da)
            for w in st:
                self.on_status(w)
            for d in da:
                self.on_data(d)

    def send_cmd(self, body):
        self.s.cmd(bytes(body))

    def send_data(self, body):
        self.s.write_data(bytes(body))


def until(e, cond, frames, step=5):
    for _ in range(0, frames, step):
        if cond(status(e)):
            return True
        e.run(step)
    return cond(status(e))


def main(rom, mb_path, out):
    os.makedirs(out, exist_ok=True)
    folder = tempfile.mkdtemp(prefix='pk3-')
    print('broker: Export and Import over the link, %s' % os.environ.get('GBLINK_SIM', 'gbagate\'s gblink_sim'))
    e = E.Emu(rom)
    T.setup(e)
    U.new_game(e)
    e.call_once(T.GIVE)
    e.run(30)
    res = T.FREE + 0x700
    e.w32(res, 0xFF)
    e.call_once(T.SAVE, defines={'RESULT': hex(res)})
    for _ in range(60):
        e.run(15)
        if e.r32(res) != 0xFF:
            break
    check('Emerald wrote its save (%d)' % e.r32(res), e.r32(res) == 1)
    _, _, data0 = T.newest(T.savedata(e))
    box0 = [data0[T.BOX0 + 80 * k:T.BOX0 + 80 * (k + 1)] for k in range(6)]
    check('box 1: two Pokemon, slots 5 and 6 empty', any(box0[0]) and any(box0[1]) and not any(box0[4] + box0[5]))
    # a record as the game keeps it, for the folder
    open(os.path.join(folder, 'A as the game keeps it.pk3'), 'wb').write(box0[1])

    # the adapter, the cable and the broker, before the editor starts
    wire = os.path.join(folder, '..', os.path.basename(folder) + '.wire')
    sim = Sim(env={'GBLINK_MP_WIRE': wire})
    log = []
    broker = B.Broker(B.Folder(folder), log.append)
    link = B.GBLink(SimTransport(sim), broker, log.append)
    try:
        link.setup()
        check('the broker set the adapter up (firmware %d.%d.%d)' % link.version, link.version is not None)
        e.w32(T.MBOX, 0)
        e.w32(T.MBOX + 4, 0)
        e.call_once(T.MONITOR, defines={'MBOX': hex(T.MBOX)})
        for _ in range(10):
            e.run(1)
            if e.r32(T.MBOX + 4):
                break
        check('the cable plugged in', e.lib.t_mp_attach(wire.encode()) == 0)
        e.write(0x02000000, open(mb_path, 'rb').read())
        e.w32(T.STATUS, 0)
        e.w32(T.MBOX, 1)
        ok = until(e, lambda s: s['magic'] == 0x42474B50, 6000, 10)
        check('the editor loaded the save', ok)
        ok = until(e, lambda s: s['broker'] == 1, 300)
        check('... and found the broker as it started (adapter: %s)' % [hex(w) for w in sim.status[-4:]], ok)
        t0 = time.time()

        # Export: START on box 1's first Pokemon, then Export
        T.key(e, START)
        T.key(e, RIGHT, 3)
        st = status(e)
        check('the slot menu offers Export (item %d)' % st['field'], st['field'] == 3)
        T.key(e, A)
        ok = until(e, lambda s: s['screen'] == SCR_LINK, 1800)
        st = status(e)
        files = sorted(os.listdir(folder))
        check('Export: sent (%d) in %.1f s, the folder: %s' % (st['last_xfer'], time.time() - t0, files),
              ok and st['last_xfer'] == 0 and len(broker.saved) == 1)
        e.shot(os.path.join(out, 'b1-export.png'))
        T.key(e, A)
        exported = broker.saved[0] if broker.saved else None
        name = os.path.basename(exported) if exported else ''
        raw = open(exported, 'rb').read() if exported else b''
        check('Export: %s, 100 bytes' % name, len(raw) == 100 and name.endswith('.pk3'))
        oracle = os.environ.get('ORACLE')
        if oracle and exported:
            r = subprocess.run(oracle.split() + ['pk3file', exported], capture_output=True, text=True)
            f = json.loads(r.stdout) if not r.returncode else None
            want = T.mon(box0[0])
            check('PKHeX opens the exported file: species %s, PID %08X, as PKHeX would save it' % (
                f and f['mon']['species_internal'], f['mon']['pid'] if f else 0),
                f and f['checksum_ok'] and f['same_as_pkhex_export'] and f['mon']['species_internal'] == want['species']
                and f['mon']['pid'] == struct.unpack('<I', box0[0][:4])[0])

        # Import, twice: START on an empty box slot lists the folder
        for slot, pick, what in ((4, name, 'the exported file'), (5, 'A as the game keeps it.pk3', 'the game\'s record')):
            T.key(e, RIGHT, slot - status(e)['cursor'])
            T.key(e, START)
            ok = until(e, lambda s: s['screen'] == SCR_IMPORT, 600)
            names = sorted(os.listdir(folder), key=str.lower)
            names = [n for n in names if n.lower().endswith('.pk3')]
            check('Import: the list (%s)' % names, ok)
            if not ok:
                print('    status: %s' % status(e))
                e.shot(os.path.join(out, 'b2-noimport-%d.png' % slot))
            T.key(e, DOWN, names.index(pick) if pick in names else 0)
            e.shot(os.path.join(out, 'b2-import-%d.png' % slot))
            T.key(e, A)
            ok = until(e, lambda s: s['screen'] == SCR_CONFIRM, 1200)
            check('Import %s: received, asked to confirm (%d)' % (what, status(e)['last_xfer']), ok)
            T.key(e, A)
            st = status(e)
            check('Import %s: placed (%d)' % (what, st['last_xfer']), st['screen'] == SCR_LINK and st['last_xfer'] == 0)
            T.key(e, A)

        # Write to cartridge
        T.key(e, SELECT, 2)
        until(e, lambda s: s['tab'] == 2, 120)
        T.key(e, DOWN, 11)
        T.key(e, A)
        T.key(e, A)
        ok = until(e, lambda s: s['writes'] == 1, 1200)
        check('written (%d)' % status(e)['last'], ok and status(e)['last'] == 0)
        print('    broker log: %s' % '; '.join(log[-6:]))
    finally:
        sim.close()

    after = T.savedata(e)
    open(os.path.join(out, 'broker-after.sav'), 'wb').write(after)
    _, _, data1 = T.newest(after)
    box1 = [data1[T.BOX0 + 80 * k:T.BOX0 + 80 * (k + 1)] for k in range(6)]
    check('the save: box 1 slot 5 is the first Pokemon, byte for byte', box1[4] == box0[0])
    check('the save: box 1 slot 6 is the second, byte for byte', box1[5] == box0[1])
    check('the save: slots 1 and 2 as they were', box1[:2] == box0[:2])
    oracle = os.environ.get('ORACLE')
    if oracle:
        r = subprocess.run(oracle.split() + ['dump', os.path.join(out, 'broker-after.sav')], capture_output=True, text=True)
        a = json.loads(r.stdout) if not r.returncode else None
        check('PKHeX opens the save, every checksum good', a and a['checksums_ok'])
        if a:
            b = [x['mon'] for x in a['boxes'] if x['box'] == 0]
            check('PKHeX: box 1 slots 5 and 6 are slots 1 and 2 (species %s %s)' % (b[4]['species'], b[5]['species']),
                  b[4] == b[0] and b[5] == b[1] and b[0]['species'] != 0)

    g = E.Emu(rom)
    T.setup(g)
    g.lib.t_savedata_put(after, len(after))
    for i in range(1500):
        if g.name_of(g.callback2()) == 'CB2_Overworld':
            break
        g.press(A if i % 3 else START, hold=3, after=9)
    check('Emerald loads it (%s)' % g.name_of(g.callback2()), g.name_of(g.callback2()) == 'CB2_Overworld')
    shutil.rmtree(folder, ignore_errors=True)
    print('broker_e2e: %s' % ('all passed' if not T.fails else '%d FAILED' % T.fails))
    return 1 if T.fails else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1], sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else 'build/broker-shots'))
