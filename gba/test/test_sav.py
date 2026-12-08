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
    want.update({
        'dex_caught': (j['dex_caught'], [1, 25, 151, 252, 386]),
        'dex_seen': (j['dex_seen'], [1, 2, 25, 151, 200, 252, 385, 386]),
        'box 4 name': (j['box_names'][3], 'FAVES'),
        'wallpapers 4, 14': ([j['box_wallpapers'][3], j['box_wallpapers'][13]], [7, 15]),
        'flags': (e['flags_set'], [0x86, 1000, 0x867, 2399]),
        'vars': (e['vars_set'], [[0, 0x1234], [200, 9], [255, 0xFFFF]]),
    })
    r = e['roamer']
    blocks = e['pokeblocks']
    want.update({
        'roamer': ([r['species'], r['active'], r['level'], r['hp'], r['pid'], r['iv32']],
                   [252, True, 40, 120, 0xCAFEBABE, 0x3FFFFFFF]),
        'clock': (e['clock'], [10, 23, 59, 58, 365, 1, 2, 3]),
        'daycare exp, seed': ([e['daycare_exp'], e['daycare_seed']], [[0, 4321], 0xDEADBEEF]),
        'daycare 2': ([e['daycare'][1][k] for k in ('species', 'nickname', 'exp', 'checksum_ok')], [25, 'PIKA', 200, True]),
        'daycare 1 empty': (e['daycare'][0]['species'], 0),
        'pokeblocks 1, 40': ([blocks[0], blocks[39]], [[3, 10, 20, 30, 40, 50, 60], [12, 255, 0, 0, 0, 0, 99]]),
        'pokeblocks 2..39 empty': (all(b == [0] * 7 for b in blocks[1:39]), True),
    })
    m = e['mail'][7]
    want.update({
        'swarm': (e['swarm'], [283, 17, 0, 3, 33, 0, 0, 354, 50, 7]),
        'gift ribbons': (e['gift_ribbons'], [1, 0, 0, 0, 0, 66, 0, 0, 0, 0, 255]),
        'PC mail 2': ([m['words'], m['author'], m['tid'], m['sid'], m['species'], m['type']],
                      [[0x100 + k for k in range(9)], 'ALISHA', 1111, 2222, 25, 122]),
        'other mail untouched': (all(x['type'] == 0 for k, x in enumerate(e['mail']) if k != 7), True),
    })
    bad = [x for x in e['frontier'] if x[4] != (1000 + 10 * x[0] + 100 * x[1] + x[2] * 3 + x[3] * 1000 % 7000) & 0xFFFF]
    want.update({
        'frontier records (%d)' % len(e['frontier']): ((len(e['frontier']), bad[:3]), (66, [])),
    })
    def text(raw, off, n):
        out = ''
        for b in raw[off:off + n]:
            if b == 0xFF:
                break
            out += ' ' if b == 0 else chr(b - 0xBB + ord('A')) if 0xBB <= b <= 0xD4 else '?'
        return out
    wn, wc, wx, mg = e['wonder_news'], e['wonder_card'], e['wonder_card_extra'], e['mixing_gift']
    u = lambda raw, off, n: int.from_bytes(bytes(raw[off:off + n]), 'little')
    want.update({
        'wonder news: PKHeX checksum, id, title, body 10': ([wn['ok'], wn['id'], wn['title'], text(wn['raw'], 8 + 400, 40)],
                                                             [True, 7, 'NEWS FOR YOU', 'LAST LINE']),
        'wonder card: PKHeX checksum, id, title': ([wc['ok'], wc['id'], wc['title']], [True, 1234, 'MYSTERY CARD']),
        # PKHeX reads only 16 bits of the ID number and the subtitle at 0x20 (the Japanese place): raw bytes here
        'wonder card: ID number, background, stamps, subtitle, footer 2 (raw)':
            ([u(wc['raw'], 8, 4), wc['raw'][0xC] >> 2 & 15, wc['raw'][0xD], text(wc['raw'], 0x36, 40), text(wc['raw'], 0x126, 40)],
             [0x12345678, 9, 6, 'SUB', 'THE END']),
        'wonder card stats: PKHeX checksum, wins, losses, trades, stamp 14':
            ([wx['ok'], wx['wins'], wx['losses'], wx['trades'], u(wx['raw'], 0xC + 26, 2)], [True, 11, 22, 33, 0xBEEF]),
        'record-mixing gift: PKHeX checksum, max, count, item': ([mg['ok'], mg['max'], mg['count'], mg['item']], [True, 5, 3, 13]),
    })
    eb = e['eberry']['raw']
    want.update({
        # PKHeX reads only the name; the rest from its bytes (pret's struct EnigmaBerry)
        'e-reader berry: PKHeX name, not Enigma': ([e['eberry']['name'], e['eberry']['enigma']], ['ABCDEF', False]),
        'e-reader berry: firmness, size, yields, hours, sour, smoothness, effect 18, hold effect, arg':
            ([eb[7], u(eb, 8, 2), eb[0xA], eb[0xB], eb[0x14], eb[0x19], eb[0x1A], eb[0x2D], eb[0x2E], eb[0x2F]],
             [3, 1234, 6, 2, 18, 40, 20, 7, 1, 50]),
        'e-reader berry: checksum = the sum of the other bytes': (u(eb, 0x30, 4), sum(eb[:0x30])),
    })
    rec = e['records']
    want.update({
        'game stats 0..51 (a new key on the way)': (rec[:52], [1000 + k for k in range(52)]),
        'trainer hill': (e['trainer_hill'], [3600, 7200, 10800, 14400]),
        'blender rpm': (e['blender_rpm'], [104, 105, 106]),
        'trendy words': (e['trendy'], [0, 7, 32]),
        'decorations': ([(k, v) for k, v in enumerate(e['decorations']) if v], [(0, 1), (59, 77), (149, 120)]),
        'painting 3': (e['paintings'][2], {'species': 263, 'nickname': 'ZIGGY', 'ot': 'MAY', 'caption': 7,
                                           'pid': 0xCAFEF00D, 'tid': 4242, 'sid': 2424}),
        'other paintings empty': ([p['species'] for k, p in enumerate(e['paintings']) if k != 2], [0] * 4),
    })
    want['hall of fame'] = (e['hof'], [
        {'at': [0, 5, 386, 77, 0x01020304, 65535, 0], 'nickname': 'DEOXYS'},
        {'at': [41, 0, 252, 100, 0xDEADBEEF, 12345, 54321], 'nickname': 'TREECKO'},
        {'at': [41, 1, 1, 5, 7, 1, 2], 'nickname': 'B'},
    ])
    sym = {0x8C4 + 2 * f for f in range(7)} | {0x8C5 + 2 * f for f in range(7) if f & 1}
    want['flags'] = (want['flags'][0], sorted(set(want['flags'][1]) | sym))
    party = j['party']
    box = {(x['box'], x['slot']): x['mon'] for x in j['boxes']}
    p, t = party[0], box[(0, 5)]
    want.update({
        'slots: party': ([len(party), p['species'], p['nickname']], [1, 25, 'PIKA']),
        'slots: party stats as PKHeX works them out': (p['stats'], p['calc_stats']),
        'slots: party HP full, level from EXP, no status, no mail':
            ([p['hp'], p['stat_level'], p['status'], p['mail_id'] & 0xFF], [p['stats'][0], p['level'], 0, 0xFF]),
        'slots: party PP restored (deposited on the way)': (p['pp'][:2], p['full_pp'][:2]),
        'slots: box 1/6 Treecko, PP full': ([t['species'], t['nickname'], t['pp'][:2]], [252, 'TREE', t['full_pp'][:2]]),
        'slots: box 1/1, 1/2 empty': ([box[(0, 0)]['species'], box[(0, 1)]['species']], [0, 0]),
        'slots: every record good': (all(x['checksum_ok'] for x in [p, t]), True),
    })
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
    print('test_sav.py: %d trainer, dex, box, event, roamer, clock, daycare and Pokeblock values and %d pouches read by PKHeX, %s' % (
        len(want), len(want_items), 'all as set' if not fails else '%d FAILED' % fails))
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1], sys.argv[2:]))
