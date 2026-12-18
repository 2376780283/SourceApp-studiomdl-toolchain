"""Independent complete VTX hierarchy and relocated payload decoding."""
import pathlib
import struct
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory() as directory:
    output = pathlib.Path(directory) / 'model.vtx'
    subprocess.run([sys.argv[1], sys.argv[2], str(output)], check=True)
    data = output.read_bytes()
    def unpack(fmt, at):
        assert 0 <= at <= len(data) - struct.calcsize(fmt)
        return struct.unpack_from(fmt, data, at)
    version, cache, stripbones, tribones, vertbones, checksum, lods, replacements, bodies, bodybase = unpack('<iiHH6I', 0)
    assert (version, cache, stripbones, tribones, vertbones, checksum, lods, bodies) == (7, 32, 1, 1, 3, 0x89abcdef, 1, 2)
    assert unpack('<2i', replacements) == (0, 0)
    triangles = 0
    endpoints = []
    for b in range(bodies):
        body = bodybase + b * 8
        models, offset = unpack('<2i', body)
        assert models == 1
        model = body + offset
        count, offset = unpack('<2i', model)
        assert count == lods
        lod = model + offset
        meshes, offset, switch = unpack('<2if', lod)
        assert meshes == (1 if b == 0 else 2) and switch == 0
        meshbase = lod + offset
        for m in range(meshes):
            mesh = meshbase + m * 9
            groups, offset, flags = unpack('<2iB', mesh)
            assert groups == (2 if b == 0 else 1) and flags == 0x80
            for g in range(groups):
                group = mesh + offset + g * 33
                nv, vo, ni, io, ns, so, flags, nt, to = unpack('<6iB2i', group)
                assert flags == 0x82 and nt == to == 0 and nv <= 65536
                if b == 0:
                    assert nv == (65536 if g == 0 else 4)
                indices = unpack('<' + str(ni) + 'H', group + io)
                assert max(indices) < nv
                for s in range(ns):
                    strip = group + so + s * 35
                    n, start, count, first, bones, flag, changes, bo, nt, to = unpack('<4ihB4i', strip)
                    assert bones == flag == 1 and changes == (1 if s == 0 else 0) and nt == to == 0
                    if changes:
                        assert unpack('<2i', strip + bo) == (0, 0)
                    assert start + n <= ni and first + count <= nv
                    assert all(first <= i < first + count for i in indices[start:start+n])
                    for i in indices[start:start+n]:
                        weights, nb, original, slots = unpack('<3sBH3s', group + vo + i * 9)
                        assert weights == b'\0\0\0' and nb == 1 and slots == b'\0\xff\xff'
                        assert original < (4 if b == 0 else 3)
                    triangles += n // 3
                    endpoints.append(strip + bo + changes * 8)
    assert triangles == 16385 * 2 + 2
    assert max(endpoints) == len(data)
