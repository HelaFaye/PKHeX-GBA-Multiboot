"""fetch_siirtc.py -- pret/pokeemerald's siirtc.c and siirtc.h, the game's own
driver for the cartridge clock, pinned, into build/ref (never committed), made
to build on the host: its GPIO port register writes become calls into the
test's model of the chip (test/siirtc_shim.h). test_rtc then checks the
editor's driver (src/rtc.c) against it, each way.

    python3 -I test/fetch_siirtc.py build/ref
"""
import os
import re
import subprocess
import sys
import tempfile

PIN = '6794a61d4d2d1efdc5a8002bd0fd05ac2a06f516'
URL = 'https://github.com/pret/pokeemerald'


def main(dest):
    out_c, out_h = os.path.join(dest, 'siirtc_host.c'), os.path.join(dest, 'siirtc.h')
    if os.path.exists(out_c) and os.path.exists(out_h):
        return 0
    os.makedirs(dest, exist_ok=True)
    with tempfile.TemporaryDirectory() as t:
        subprocess.run(['git', '-C', t, 'init', '-q'], check=True)
        subprocess.run(['git', '-C', t, 'fetch', '-q', '--depth', '1', URL, PIN], check=True)
        show = lambda p: subprocess.run(['git', '-C', t, 'show', 'FETCH_HEAD:' + p], check=True,
                                        capture_output=True, text=True).stdout
        c, h = show('src/siirtc.c'), show('include/siirtc.h')
    h = h.replace('#include "gba/gba.h"', '#include "siirtc_shim.h"')
    c = c.replace('#include "gba/gba.h"', '#include "siirtc_shim.h"').replace('#include "config.h"\n', '')
    c = re.sub(r'#define GPIO_PORT_(DATA|DIRECTION|READ_ENABLE) .*\n', '', c)
    c = c.replace('extern vu16 GPIOPortDirection;\n', '')
    c = re.sub(r'GPIO_PORT_DATA = (.+?);', r'gpio_data(\1);', c)
    c = re.sub(r'(?:GPIO_PORT_DIRECTION|GPIOPortDirection) = (.+?);', r'gpio_dir(\1);', c)
    c = re.sub(r'GPIO_PORT_READ_ENABLE = (.+?);', r'gpio_enable(\1);', c)
    c = c.replace('GPIO_PORT_DATA', 'gpio_read()')
    for left in ('GPIO_PORT', 'GPIOPort'):
        if left in c:
            sys.exit('fetch_siirtc: a GPIO access was left unconverted')
    open(out_h, 'w').write(h)
    open(out_c, 'w').write('/* pret/pokeemerald %s src/siirtc.c, GPIO accesses as calls (test/fetch_siirtc.py) */\n'
                           % PIN + c)
    print('siirtc: pret/pokeemerald at %s' % PIN)
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1]))
