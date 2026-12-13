"""Bounded, fixture-scoped independent VVD/VTX cross-check; not a general reader.
Body/mesh bases below are known fixture facts, not inferred from absent MDL.
"""
import pathlib
import struct
import subprocess
import sys
import tempfile


def check(vvd, vtx):
    def read(data, fmt, at):
        if at < 0 or at > len(data) - struct.calcsize(fmt):
            raise ValueError('span outside file')
        return struct.unpack_from(fmt, data, at)
    def need(value):
        if not value:
            raise ValueError('companion contract differs')
    h = read(vvd, '<16I', 0)
    need(h[:4] == (0x56534449, 4, 0x1234abcd, 1))
    need(h[4:12] == (6,) * 8 and h[12:] == (0, 0, 64, 352) and len(vvd) == 448)
    f = read(vtx, '<iiHH6I', 0)
    need(f == (7, 32, 2, 2, 3, h[2], 1, 36, 2, 44))
    need(read(vtx, '<2i', f[7]) == (0, 0))
    for b in range(2):
        body = f[9] + b * 8
        n, offset = read(vtx, '<2i', body); need(n == 1)
        model = body + offset
        n, offset = read(vtx, '<2i', model); need(n == 1)
        lod = model + offset
        n, offset, switch = read(vtx, '<2if', lod); need(n == 1 and switch == 0)
        mesh = lod + offset
        n, offset, flags = read(vtx, '<2iB', mesh); need(n == 1 and flags == 0x80)
        group = mesh + offset
        nv, vo, ni, io, ns, so, flags, nt, to = read(vtx, '<6iB2i', group)
        need((nv, ni, ns, flags, nt, to) == (3, 3, 1, 0x82, 0, 0))
        strip = group + so
        n, start, count, first, blend, flag, changes, bo, nt, to = read(vtx, '<4ihB4i', strip)
        need((n, start, count, first, blend, flag, changes, nt, to) == (3, 0, 3, 0, 2, 1, 2, 0, 0))
        assignments = dict(read(vtx, '<2i', strip + bo + i * 8) for i in range(changes))
        need(assignments == {0: 0, 1: 1})
        indices = read(vtx, '<3H', group + io)
        need(indices == (0, 1, 2))
        for i in indices:
            weights, nb, original, slots = read(vtx, '<3sBH3s', group + vo + i * 9)
            need(original == i and nb == (2 if i == 2 else 1))
            # Fixture: body b starts at b*3, sole mesh starts at body vertex 0.
            vertex = read(vvd, '<3f3BB3f3f2f', h[14] + (b * 3 + original) * 48)
            need(vertex[6] == nb)
            need(abs(sum(vertex[:nb]) - 1) < 1e-6)
            for w in range(nb):
                need(weights[w] == w and slots[w] in assignments)
                need(assignments[slots[w]] == vertex[3 + weights[w]])
            need(weights[nb:] == bytes(3-nb) and slots[nb:] == bytes([255])*(3-nb))


with tempfile.TemporaryDirectory() as directory:
    vvd_path, vtx_path = [pathlib.Path(directory) / name for name in ('model.vvd', 'model.vtx')]
    subprocess.run([sys.argv[1], sys.argv[2], str(vvd_path), str(vtx_path)], check=True)
    vvd, vtx = vvd_path.read_bytes(), vtx_path.read_bytes()
    check(vvd, vtx)
    mutations = []
    for offset, value in ((16, 0), (36, 1000000), (48, 0x7fffffff)):
        altered = bytearray(vtx); struct.pack_into('<I', altered, offset, value)
        mutations.append((vvd, altered))
    altered = bytearray(vvd); altered[64 + 2*48 + 13] = 0
    mutations.append((altered, vtx))  # second weight bone no longer matches palette
    mutations.append((vvd, vtx[:-1]))
    for pair in mutations:
        try:
            check(*pair)
        except ValueError:
            continue
        raise AssertionError('corruption accepted')
