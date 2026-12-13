"""Independent local texture-table/skin decoding, no writer helpers."""
import pathlib
import struct
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory) / 'materials.bin'
    subprocess.run([sys.argv[1], sys.argv[2], str(path)], check=True)
    data = path.read_bytes()
    assert len(data) == 156
    for i, name in enumerate((b'materials/first', b'second')):
        owner = i * 64
        offset, = struct.unpack_from('<i', data, owner)
        assert data[owner+offset:].split(b'\0', 1)[0] == name
        assert data[owner+4:owner+64] == bytes(60)
    assert struct.unpack_from('<2h', data, 152) == (0, 1)
    # Relocation: names remain record-relative when embedding the whole block.
    embedded = bytes(512) + data
    for i, name in enumerate((b'materials/first', b'second')):
        owner = 512 + i * 64
        offset, = struct.unpack_from('<i', embedded, owner)
        assert embedded[owner+offset:].split(b'\0', 1)[0] == name
