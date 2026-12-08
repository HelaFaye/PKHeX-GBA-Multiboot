"""test_fields.py -- every PK3 field the editor writes, read back by PKHeX.

    python3 -I test/test_fields.py <dir> <oracle command...>

<dir> holds what build/test_fields wrote: one encrypted record per field
(<n>.pk3) and expected.tsv, the value each was set to. The oracle (PKHeX.Core)
reads each record, and the field must read the same in PKHeX.
"""
import json
import os
import subprocess
import sys

STATS = ['HP', 'Atk', 'Def', 'Spe', 'SpA', 'SpD']
CONTEST = ['Cool', 'Beauty', 'Cute', 'Smart', 'Tough', 'Sheen']
RIBBONS = ['Champion', 'Winning', 'Victory', 'Artist', 'Effort', 'Battle Champ', 'Regional Champ',
           'National Champ', 'Country', 'National', 'Earth', 'World']
PARTY_STATS = ['Max HP', 'Attack', 'Defense', 'Speed', 'Sp. Atk', 'Sp. Def']


def swap12(v):
    """PKHeX's MarkingValue swaps bits 1 and 2 of the stored byte."""
    b1, b2 = v >> 1 & 1, v >> 2 & 1
    return v & ~6 | b2 << 1 | b1 << 2


def read(name, j):
    """The field `name` as PKHeX sees it, in the record's own terms."""
    simple = {
        'Species': 'species_internal', 'EXP': 'exp', 'PID': 'pid', 'Held item': 'item',
        'Friendship': 'friendship', 'Pokerus strain': 'pokerus_strain', 'Pokerus days': 'pokerus_days',
        'Language': 'language', 'Met location': 'met_location', 'Met level': 'met_level',
        'Origin game': 'version', 'Ball': 'ball', 'TID': 'tid_raw', 'SID': 'sid_raw', 'OT gender': 'ot_gender',
        'Unused 1E': 'sanity', 'Level': 'stat_level', 'HP': 'hp',
        'Nickname': 'nickname', 'OT name': 'ot',
    }
    if name in simple:
        return j[simple[name]]
    flags = {'Ability': 'ability_bit', 'Is egg': 'is_egg_iv', 'Egg flag': 'flag_egg', 'Has species': 'flag_has_species',
             'Bad egg': 'flag_bad_egg', 'Fateful': 'fateful'}
    if name in flags:
        return int(j[flags[name]])
    if name == 'Status':
        return j['status'] & 0xFFFFFFFF
    if name == 'Mail ID':
        return j['mail_id'] & 0xFF
    if name == 'Markings':
        return swap12(j['markings'])
    if name.startswith('IV ') or name.startswith('EV '):
        return j['ivs' if name[0] == 'I' else 'evs'][STATS.index(name[3:])]
    if name in CONTEST:
        return j['contest'][CONTEST.index(name)]
    for k, w in (('Move ', 'moves'), ('PP Ups ', 'pp_ups'), ('PP ', 'pp')):
        if name.startswith(k):
            return j[w][int(name[len(k):]) - 1]
    if name.endswith(' ribbons'):
        return j['ribbons_contest'][['Cool', 'Beauty', 'Cute', 'Smart', 'Tough'].index(name.split()[0])]
    if name in RIBBONS:
        return int(j['ribbons'][RIBBONS.index(name)])
    if name == 'Unused ribbon bits':
        return sum(int(b) << k for k, b in enumerate(j['ribbons_unused']))
    if name in PARTY_STATS:
        return j['stats'][PARTY_STATS.index(name)]
    raise KeyError(name)


def main(d, oracle):
    fails = n = files = 0
    for line in open(os.path.join(d, 'expected.tsv')):
        idx, name, kind, want = line.rstrip('\n').split('\t')
        r = subprocess.run(oracle + ['pk3', os.path.join(d, idx + '.pk3')], capture_output=True, text=True)
        if r.returncode:
            print('  FAIL  %s: the oracle could not read it: %s' % (name, r.stderr.strip()[:200]))
            fails += 1
            continue
        j = json.loads(r.stdout)
        got = read(name, j)
        ok = (got == want) if kind == 'text' else (got == int(want))
        n += 1
        if not ok:
            fails += 1
            print('  FAIL  %-20s set %s, PKHeX reads %r' % (name, want, got))
        # the same record as the editor exports it: a file PKHeX opens, the
        # bytes PKHeX would write (but for the bad-egg flag, which PKHeX
        # clears whenever it sets a checksum), and the field as set
        r = subprocess.run(oracle + ['pk3file', os.path.join(d, idx + '.file.pk3')], capture_output=True, text=True)
        f = json.loads(r.stdout) if not r.returncode else None
        files += 1
        if (f is None or not f['checksum_ok'] or (not f['same_as_pkhex_export'] and name != 'Bad egg')
                or read(name, f['mon']) != got):
            fails += 1
            print('  FAIL  %-20s exported: %s' % (name, f if f else r.stderr.strip()[:200]))
    print('test_fields.py: %d fields read by PKHeX, %d exported .pk3 files opened by it, %s'
          % (n, files, 'all as set' if not fails else '%d FAILED' % fails))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1], sys.argv[2:]))
