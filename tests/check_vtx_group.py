"""Independent packed-layout decoding; no production reader/shared field constants."""
import pathlib
import struct
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory() as directory:
    output = pathlib.Path(directory) / 'group.bin'
    subprocess.run([sys.argv[1], sys.argv[2], str(output)], check=True)
    data = output.read_bytes()
    nv, vo, ni, io, ns, so, flags, nt, to = struct.unpack_from('<6iB2i', data)
    assert (nv, vo, ni, io, ns, so, flags, nt, to) == (6, 33, 6, 87, 2, 99, 0x82, 0, 0)
    assert struct.unpack_from('<6H', data, io) == (0, 1, 2, 3, 4, 5)
    for v in range(nv):
        weights, count, original, slots = struct.unpack_from('<3sBH3s', data, vo + v * 9)
        assert weights == b'\0\0\0' and count == 1 and original == v
        assert slots == b'\0\xff\xff'
    for s in range(ns):
        owner = so + s * 35
        n, start, count, first, bones, flag, changes, offset, nt, to = struct.unpack_from('<4ihB4i', data, owner)
        assert (n, start, count, first, bones, flag, changes, nt, to) == (3, s * 3, 3, s * 3, 1, 1, 1 if s == 0 else 0, 0, 0)
        assert owner + offset == 169 + s * 8
        if changes:
            assert struct.unpack_from('<2i', data, owner + offset) == (0, 0)
    assert len(data) == 177
