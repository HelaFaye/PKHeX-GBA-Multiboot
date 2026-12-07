"""no_assets.py -- the multiboot image carries none of the game's artwork:
sprites are read from the cartridge while the editor runs, never packed in.

    python3 -I test/no_assets.py <editor.mb> <emerald.gba> <pokeemerald.sym>

Every Pokemon icon (both frames), every item icon (decompressed) and every
icon palette in the ROM is cut into 32-byte pieces (one tile, or one
palette); a piece that is not blank must not appear anywhere in the image.
The tables are found by pret's symbols, independently of the editor's own
search.
"""
import struct
import sys


def sym(path):
    out = {}
    for line in open(path):
        p = line.split()
        if len(p) == 4:
            out[p[3]] = int(p[0], 16)
    return out


def lz77(d, o):
    """The GBA's LZ77 (0x10), as the BIOS decodes it."""
    n = struct.unpack('<I', d[o:o + 4])[0] >> 8
    out, i = bytearray(), o + 4
    while len(out) < n:
        flags = d[i]
        i += 1
        for b in range(7, -1, -1):
            if len(out) >= n:
                break
            if flags >> b & 1:
                ln, disp = (d[i] >> 4) + 3, ((d[i] & 15) << 8 | d[i + 1]) + 1
                i += 2
                for _ in range(ln):
                    out.append(out[-disp])
            else:
                out.append(d[i])
                i += 1
    return bytes(out[:n])


def main(mb_path, rom_path, sym_path):
    mb, rom, s = open(mb_path, 'rb').read(), open(rom_path, 'rb').read(), sym(sym_path)
    u32 = lambda o: struct.unpack('<I', rom[o:o + 4])[0]
    art = []
    t = s['gMonIconTable'] - 0x08000000
    for k in range(440):
        o = u32(t + 4 * k) - 0x08000000
        art.append(('icon %d' % k, rom[o:o + 1024]))
    p = s['gMonIconPalettes'] - 0x08000000
    art.append(('icon palettes', rom[p:p + 0x60]))
    it = s['gItemIconTable'] - 0x08000000
    for k in range(377):
        art.append(('item %d' % k, lz77(rom, u32(it + 8 * k) - 0x08000000)))
        art.append(('item palette %d' % k, lz77(rom, u32(it + 8 * k + 4) - 0x08000000)))
    pieces = found = 0
    for name, data in art:
        for k in range(0, len(data) - 31, 32):
            piece = data[k:k + 32]
            if len(set(piece)) < 3:          # blank, or nearly: says nothing
                continue
            pieces += 1
            if piece in mb:
                found += 1
                if found <= 5:
                    print('  FAIL  %s, bytes %d..%d, are in the image at %#x' % (name, k, k + 31, mb.find(piece)))
    print('no_assets: %d pieces of the ROM\'s artwork checked against %s (%d bytes): %s' % (
        pieces, mb_path, len(mb), 'none in it' if not found else '%d FOUND' % found))
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main(*sys.argv[1:4]))
