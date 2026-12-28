# puts a (false) signature behind a program of Windows, as signtool does: filled up to a multiple of 8, the place in the header
import struct
import sys
d = bytearray(open(sys.argv[1], "rb").read())
pe = struct.unpack_from("<I", d, 0x3C)[0]
folders = pe + 24 + (112 if struct.unpack_from("<H", d, pe + 24)[0] == 0x20B else 96)
d += b"\0" * (-len(d) % 8)
at = len(d)
d += struct.pack("<IHH", 1024, 0x200, 2) + b"\x30" * 1016
struct.pack_into("<II", d, folders + 32, at, 1024)
open(sys.argv[2], "wb").write(d)
