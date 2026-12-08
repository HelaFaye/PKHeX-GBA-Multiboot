"""PKHeX judges the records test_legal wrote: the base must be legal, and every
copy this checker reports must be one PKHeX fails too (or, for the checksum,
one whose checksum PKHeX finds wrong).

    python3 test_legal.py <dir> <oracle command...>
"""
import json
import os
import subprocess
import sys


def main(d, oracle):
    cases = [line.split(' ', 1) for line in open(os.path.join(d, 'cases.txt')).read().splitlines()]
    files = [os.path.join(d, c[0] + '.pk3') for c in cases]
    r = subprocess.run(oracle + ['legal'] + files, capture_output=True, text=True)
    if r.returncode:
        print(r.stderr)
        return 1
    pk = {os.path.splitext(v['file'])[0]: v for v in json.loads(r.stdout)}
    fails = 0
    for c in cases:
        name, ours = c[0], (c[1] if len(c) > 1 else '')
        v = pk[name]
        if name in ('base', 'egg', 'hatched'):          # the bases: legal to both
            ok = v['valid'] and not ours
        elif name == 'checksum':
            ok = not v['checksum_ok'] and bool(ours)
        else:
            ok = not v['valid'] and bool(ours)
        fails += not ok
        print('  %-5s %-15s ours: %-40s PKHeX: %s' % ('ok' if ok else 'FAIL', name, ours or '-',
                                                     'legal' if v['valid'] else ', '.join(v['issues'][:3])))
    print('test_legal.py: %d records judged by PKHeX, %s' % (len(cases), '%d FAILED' % fails if fails else 'all agree'))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1], sys.argv[2:]))
