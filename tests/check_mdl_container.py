"""Independent fixture decoder: experimental header408/model156 profile only."""
import pathlib
import struct
import subprocess
import sys
import tempfile


def check(d):
    def need(ok):
        if not ok:
            raise ValueError('container contract differs')
    def r(fmt, at):
        need(0 <= at <= len(d) - struct.calcsize(fmt))
        return struct.unpack_from(fmt, d, at)
    def text(at):
        need(408 <= at < len(d))
        end = d.find(b'\0', at)
        need(end >= 0)
        return d[at:end]
    need(r('<3I', 0) == (0x54534449, 49, 0x12345678))
    need(r('<I', 76)[0] == len(d))
    need(d[12:29] == b'experimental.mdl\0')
    na, animation, ns, seq = r('<4I', 180)
    need(na == ns == 1)
    need(seq + r('<i', seq)[0] == 0)
    need(text(seq + r('<i', seq+4)[0]) == b'__bind')
    need(text(seq + r('<i', seq+8)[0]) == b'')
    need(r('<i', seq+16) == (-1,))
    need(r('<I', seq+56) == (1,))
    need(r('<H', seq+r('<i', seq+60)[0]) == (0,))
    need(r('<4i', seq+68) == (1, 1, -1, -1))
    need(r('<2f', seq+r('<i', seq+156)[0]) == (1.0, 1.0))
    need(animation + r('<i', animation)[0] == 0)
    need(text(animation + r('<i', animation+4)[0]) == b'__bind')
    need(r('<f2I', animation+8) == (30.0, 0, 1))
    need(d[animation+20:animation+52] == bytes(32))
    block, index = r('<2I', animation+52)
    need(block == 0 and index == 100)
    need(r('<BBh', animation+index) == (255, 0, 0))
    need(d[animation+60:animation+100] == bytes(40))
    bones, bo = r('<2I', 156)
    need(bones == 2 and bo == 408)
    for i in range(bones):
        at = bo + i * 216
        need(text(at + r('<i', at)[0]) in (b'root', b'child'))
        need(r('<I', at + 160)[0] == 0x400)
        need(r('<I', at + 180)[0] == 1)
    lookup = r('<I', 364)[0]
    need(d[lookup:lookup+2] == bytes([1, 0]))
    bodies, body = r('<2I', 232)
    need(bodies == 2)
    for b in range(bodies):
        owner = body + b * 16
        need(text(owner + r('<i', owner)[0]) != b'')
        need(r('<2I', owner + 4) == (1, 1))
        model = owner + r('<i', owner + 12)[0]
        r('<156B', model)
        need(d[model+100:model+156] == bytes(56))
        nm, offset, nv, vb, tb = r('<5I', model + 72)
        need((nm, nv, vb, tb) == (1, 3, b * 144, b * 48))
        mesh = model + offset
        need(mesh == model + 156)
        need(mesh + r('<i', mesh + 4)[0] == model)
        need(r('<I', mesh) == (b,))
        need(r('<2I', mesh + 8) == (3, 0))
        need(r('<I', mesh + 32) == (b,))
        need(r('<8I', mesh + 52) == (3,) * 8)
        need(d[mesh+84:mesh+116] == bytes(32))
    nt, texture = r('<2I', 204)
    need(nt == 2)
    names = [text(texture + i*64 + r('<i', texture+i*64)[0]) for i in range(nt)]
    need(names[0] != names[1] and names[1] == b'second_material')
    refs, families, skin = r('<3I', 220)
    need((refs, families) == (2, 1) and r('<2H', skin) == (0, 1))
    nd, dirs = r('<2I', 212)
    need(nd == 2 and [text(r('<I', dirs+i*4)[0]) for i in range(nd)] == [b'models/test/', b''])
    need(text(r('<I', 308)[0]) == b'default')
    need(r('<I', 400) == (0,))


with tempfile.TemporaryDirectory() as tmp:
    path = pathlib.Path(tmp) / 'experimental.mdl'
    subprocess.run([sys.argv[1], sys.argv[2], str(path)], check=True)
    data = path.read_bytes()
    check(data)
    body = struct.unpack_from('<I', data, 236)[0]
    second = body + 16
    model = second + struct.unpack_from('<i', data, second + 12)[0]
    mesh = model + struct.unpack_from('<i', data, model + 76)[0]
    animation = struct.unpack_from('<I', data, 184)[0]
    sequence = struct.unpack_from('<I', data, 192)[0]
    for field in (188, 192, sequence, sequence+4, sequence+60, sequence+156, 180, 184, animation, animation+4, animation+16, animation+52, animation+56,
                  76, 160, 208, 216, 228, 236, 308, 364,
                  model + 76, model + 84, model + 88, model + 100, mesh, mesh + 4):
        bad = bytearray(data)
        struct.pack_into('<I', bad, field, 0x7fffffff)
        try:
            check(bad)
        except ValueError:
            continue
        raise AssertionError('corruption accepted')
