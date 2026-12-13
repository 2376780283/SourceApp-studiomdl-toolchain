"""Local branch body/model/mesh byte decoder, not a complete MDL reader."""
import pathlib
import struct
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory) / 'body.bin'
    subprocess.run([sys.argv[1], sys.argv[2], str(path)], check=True)
    data = path.read_bytes()
    for b in range(2):
        owner = b * 16
        name, count, base, offset = struct.unpack_from('<4i', data, owner)
        assert count == base == 1
        assert data[owner+name:].split(b'\0', 1)[0] == (b'body' if b == 0 else b'second')
        model = owner + offset
        assert data[model:model+64].split(b'\0', 1)[0] == (b'body' if b == 0 else b'second')
        nm, mo, nv, vo, to = struct.unpack_from('<5i', data, model+72)
        assert (nm, nv, vo, to) == (1, 3, b*144, b*48)
        assert data[model+108:model+156] == bytes(48)
        mesh = model + mo
        material, back, count, first = struct.unpack_from('<4i', data, mesh)
        assert (material, mesh+back, count, first) == (0, model, 3, 0)
        assert struct.unpack_from('<i', data, mesh+32)[0] == b
        assert struct.unpack_from('<8i', data, mesh+52) == (3,)*8
        assert data[mesh+84:mesh+116] == bytes(32)
