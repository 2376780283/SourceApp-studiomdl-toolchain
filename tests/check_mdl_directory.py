"""Directory entries use MDL-file-relative, not local owner-relative offsets."""
import pathlib
import struct
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory() as directory:
    path = pathlib.Path(directory) / 'directories.bin'
    subprocess.run([sys.argv[1], str(path)], check=True)
    block = path.read_bytes()
    assert len(block) == 36
    file = bytes(512) + block
    offsets = struct.unpack_from('<3i', file, 512)
    assert offsets == (524, 535, 536)
    for offset, name in zip(offsets, (b'toolchain/', b'', b'Mixed\\Path')):
        assert file[offset:].split(b'\0', 1)[0] == name
    assert block[35:] == b'\0'
