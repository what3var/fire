# The Win32 resources of a program (a .res that windres made from it): the icon group 102 of the file type with the .png has one image of 32x32 and 32
# bits, and that image is the PNG as it is; the group 104 (the .ico) has the 3 images of it. Usage: checkres.py <file.res> <type.png>
import struct, sys

data = open(sys.argv[1], "rb").read()
png = open(sys.argv[2], "rb").read()
res = {}
at = 0
while at + 32 <= len(data):
    size, header = struct.unpack_from("<II", data, at)
    q = at + 8
    def ident(q):
        if data[q:q + 2] == b"\xff\xff":
            return struct.unpack_from("<H", data, q + 2)[0], q + 4
        end = q
        while data[end:end + 2] != b"\0\0":
            end += 2
        return data[q:end].decode("utf-16-le"), end + 2
    rtype, q = ident(q)
    name, q = ident(q)
    body = data[at + header:at + header + size]
    res[(rtype, name)] = body
    at = (at + header + size + 3) & ~3

def group(gid):
    g = res[(14, gid)]
    count = struct.unpack_from("<H", g, 4)[0]
    return [struct.unpack_from("<BBBBHHIH", g, 6 + 14 * i) for i in range(count)]

g102 = group(102)
assert len(g102) == 1, g102
w, h, colors, _, planes, bits, size, iid = g102[0]
assert (w, h, bits, planes, size) == (32, 32, 32, 1, len(png)), g102
assert res[(3, iid)] == png, "the image of the group 102 is not the PNG"
g104 = group(104)
assert len(g104) == 3, g104
for e in g104:
    assert (3, e[7]) in res and len(res[(3, e[7])]) == e[6], e
assert len(group(1)) == 3
print("ok")
