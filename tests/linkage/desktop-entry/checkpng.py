# The PNGs forge wrote from app/deskapp.ico (build/desktop.c): each one valid (CRCs, zlib), the sizes, and the pixels of the BMP images decoded
# (8 bit with a palette and the AND mask, 24 bit). Usage: python3 -I checkpng.py <folder of the program>
import struct, sys, zlib, os

def read(path):
    d = open(path, 'rb').read()
    assert d[:8] == b'\x89PNG\r\n\x1a\n', path
    at, idat, w = 8, b'', None
    while at < len(d):
        n, = struct.unpack('>I', d[at:at + 4])
        t, body = d[at + 4:at + 8], d[at + 8:at + 8 + n]
        crc, = struct.unpack('>I', d[at + 8 + n:at + 12 + n])
        assert zlib.crc32(t + body) & 0xffffffff == crc, (path, t)
        if t == b'IHDR':
            w, h, depth, ctype = struct.unpack('>IIBB', body[:10])
            assert depth == 8 and ctype == 6, (path, depth, ctype)
        elif t == b'IDAT':
            idat += body
        at += 12 + n
    raw = zlib.decompress(idat)
    rows = []
    for y in range(h):
        line = raw[y * (w * 4 + 1):(y + 1) * (w * 4 + 1)]
        assert line[0] == 0, path
        rows.append([tuple(line[1 + x * 4:5 + x * 4]) for x in range(w)])
    return w, h, rows

folder = sys.argv[1]
hicolor = os.path.join(folder, 'icons', 'hicolor')
w, h, px = read(os.path.join(hicolor, '16x16', 'apps', 'deskapp.png'))
assert (w, h) == (16, 16)
assert px[0][0][3] == 0, px[0][0]                 # the AND mask: transparent
assert px[0][1] == (255, 0, 0, 255), px[0][1]     # palette 0: red (the top row first)
assert px[2][12] == (0, 255, 0, 255), px[2][12]   # palette 1: green
assert px[12][12] == (0, 0, 255, 255), px[12][12] # palette 2: blue
w, h, px = read(os.path.join(hicolor, '24x24', 'apps', 'deskapp.png'))
assert (w, h) == (24, 24) and px[5][7] == (10, 20, 30, 255), px[5][7]
w, h, px = read(os.path.join(hicolor, '48x48', 'apps', 'deskapp.png'))
assert (w, h) == (48, 48) and px[0][0] == (200, 100, 50, 255)
w, h, px = read(os.path.join(folder, 'deskapp.png'))  # the largest
assert (w, h) == (48, 48)
w, h, px = read(os.path.join(hicolor, '32x32', 'mimetypes', 'application-x-fire-deskapp.png'))
assert (w, h) == (32, 32) and px[3][3] == (0, 128, 255, 255)
print('png ok')
