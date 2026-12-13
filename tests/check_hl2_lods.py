"""Fixture-scoped HL2 VVD LOD/fixup validation, not full MDL/VTX/ANI acceptance."""
import math
import pathlib
import struct
import sys


def check(data):
    def need(ok):
        if not ok:
            raise ValueError('HL2 VVD contract differs')
    def read(fmt, at):
        size = struct.calcsize(fmt)
        need(0 <= at <= len(data) - size)
        return struct.unpack_from(fmt, data, at)
    h = read('<16I', 0)
    need(h[0:2] == (0x56534449, 4) and 1 <= h[3] <= 8)
    counts = h[4:12]
    need(0 < counts[0] <= 1000000 and all(a >= b > 0 for a, b in zip(counts, counts[1:])))
    nf, table, vertices, tangents = h[12:]
    need(nf <= 100000 and 64 <= table <= vertices and table + nf * 12 <= vertices)
    need(vertices + counts[0] * 48 <= tangents and tangents + counts[0] * 16 == len(data))
    fixups = []
    for i in range(nf):
        lod, first, count = read('<3I', table + i * 12)
        need(lod < h[3] and count > 0 and first <= counts[0] and count <= counts[0] - first)
        fixups.append((lod, first, count))
    if fixups:
        # RootLOD0 must cover every stored vertex exactly once, regardless of table order.
        intervals = sorted((first, first + count) for _, first, count in fixups)
        end = 0
        for first, last in intervals:
            need(first == end)
            end = last
        need(end == counts[0])
        for lod in range(h[3]):
            need(sum(count for level, _, count in fixups if level >= lod) == counts[lod])
    for i in range(counts[0]):
        v = read('<3f3BB3f3f2f', vertices + i * 48)
        need(1 <= v[6] <= 3 and all(math.isfinite(x) for x in v[:3] + v[7:]))
        need(all(-1e-6 <= w <= 1 + 1e-6 for w in v[:3]) and abs(sum(v[:v[6]]) - 1) < 1e-4)
    return counts[:h[3]], nf


root = pathlib.Path(sys.argv[1]) / 'hl2-model'
for name in ('classic', 'classic_legs', 'classic_torso', 'fast', 'poison'):
    data = (root / (name + '.vvd')).read_bytes()
    print(name, check(data))
    mdl = (root / (name + '.mdl')).read_bytes()
    if struct.unpack_from('<I', mdl, 8)[0] != struct.unpack_from('<I', data, 8)[0]:
        raise ValueError('MDL/VVD checksum differs')
    mutations = [data[:63], data[:-1]]
    altered = bytearray(data)
    struct.pack_into('<I', altered, 56, 0x7fffffff)
    mutations.append(altered)
    nf = struct.unpack_from('<I', data, 48)[0]
    if nf:
        altered = bytearray(data)
        table = struct.unpack_from('<I', data, 52)[0]
        struct.pack_into('<I', altered, table, 7)
        mutations.append(altered)
        altered = bytearray(data)
        struct.pack_into('<I', altered, table + 4, 0x7fffffff)
        mutations.append(altered)
    for bad in mutations:
        try:
            check(bad)
        except ValueError:
            continue
        raise AssertionError('corruption accepted')
    tx = (root / (name + '.dx90.vtx')).read_bytes()
    if name == 'fast':
        if tx:
            raise ValueError('fast fixture changed: reassess missing companion')
        print('fast: empty DX90 VTX; full group validation unavailable')
    else:
        if len(tx) < 36 or struct.unpack_from('<I', tx, 16)[0] != struct.unpack_from('<I', data, 8)[0]:
            raise ValueError('VTX checksum/header differs')
