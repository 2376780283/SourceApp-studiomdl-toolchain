"""Independent bind bone field decoding and serialized matrix check."""
import math
import pathlib
import struct
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory) / 'bones.bin'
    subprocess.run([sys.argv[1], str(path)], check=True)
    data = path.read_bytes()
    for i in range(2):
        owner = i * 216
        name, parent, *controllers = struct.unpack_from('<8i', data, owner)
        assert data[owner+name:].split(b'\0', 1)[0] == (b'root', b'child')[i]
        assert parent == i-1 and controllers == [-1]*6
        assert struct.unpack_from('<3f', data, owner+32) == ((10,20,30) if i == 0 else (2,0,0))
        q = struct.unpack_from('<4f', data, owner+44)
        expected = (0, 0, math.sqrt(.5), math.sqrt(.5)) if i == 0 else (0,0,0,1)
        assert all(abs(a-b) < 1e-6 for a,b in zip(q, expected))
        assert data[owner+72:owner+96] == bytes(24)
        inverse = struct.unpack_from('<12f', data, owner+96)
        # Global origin is (10,20+2*i,30), rotation Rz(90).
        expected = (0,1,0,-20-2*i,-1,0,0,10,0,0,1,-30)
        assert all(abs(a-b) < 1e-5 for a,b in zip(inverse, expected))
        origin = (10,20+2*i,30)
        for r in range(3):
            assert abs(sum(inverse[r*4+c]*origin[c] for c in range(3))+inverse[r*4+3]) < 1e-5
        assert struct.unpack_from('<4f', data, owner+144) == (0,0,0,1)
        flags, proc, index, physics, surface, contents = struct.unpack_from('<6i', data, owner+160)
        assert (flags,proc,index,physics,contents) == (0x100,0,0,-1,1)
        assert data[owner+surface:].split(b'\0',1)[0] == (b'default',b'metal')[i]
        assert data[owner+184:owner+216] == bytes(32)
