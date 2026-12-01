"""test_sav.py -- the save test_sav.c wrote, read by PKHeX: the trainer and the
bag as set, with Emerald's security key applied as PKHeX applies it.

    python3 -I test/test_sav.py <out.sav> <oracle command...>
"""
import json
import subprocess
import sys


def main(path, oracle):
    r = subprocess.run(oracle + ['dump', path, 'E'], capture_output=True, text=True)
    if r.returncode:
        print('  FAIL  the oracle could not read it: %s' % r.stderr[:300])
        return 1
    j = json.loads(r.stdout)
    t, e = j['trainer'], j['emerald']
    want = {
        'checksums': (j['checksums_ok'], True), 'name': (t['name'], 'ALISHA'), 'gender': (t['gender'], 0),
        'tid': (t['tid'], 4242), 'sid': (t['sid'], 777), 'money': (t['money'], 987654), 'coins': (t['coins'], 1234),
        'hours': (t['hours'], 123), 'minutes': (t['minutes'], 45), 'seconds': (t['seconds'], 6),
        'frames': (e['frames'], 7), 'bp': (e['bp'], 321), 'bp_earned': (e['bp_earned'], 999),
        'berry_powder': (e['berry_powder'], 55555), 'registered_item': (e['registered_item'], 259),
        'button_mode': (e['button_mode'], 1), 'security_key': (e['security_key'], 0x9E3779B9),
    }
    pouches = {p['type']: p['items'] for p in j['pouches']}
    want_items = {'Items': [[13, 42], [17, 5]], 'KeyItems': [[259, 1]], 'Balls': [[4, 77]], 'TMHMs': [[289, 3]],
                  'Berries': [[133, 500]], 'PCItems': [[1, 999]]}
    fails = 0
    for k, (got, exp) in want.items():
        if got != exp:
            fails += 1
            print('  FAIL  %-16s PKHeX reads %r, set %r' % (k, got, exp))
    for k, exp in want_items.items():
        if pouches.get(k) != exp:
            fails += 1
            print('  FAIL  pouch %-10s PKHeX reads %r, set %r' % (k, pouches.get(k), exp))
    print('test_sav.py: %d trainer values and %d pouches read by PKHeX, %s' % (
        len(want), len(want_items), 'all as set' if not fails else '%d FAILED' % fails))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1], sys.argv[2:]))
