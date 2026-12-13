"""Independent stdlib decoder: checks actual serialized bytes, not writer helpers."""
import pathlib
import struct
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory(prefix='toolchain-vvd-') as directory:
    output = pathlib.Path(directory) / 'sample.vvd'
    subprocess.run([sys.argv[1], str(output)], check=True)
    data = output.read_bytes()
    header = struct.unpack_from('<16I', data)
    assert header == (0x56534449, 4, 0x12345678, 1, *([2] * 8), 0, 0, 64, 160)
    first = struct.unpack_from('<3f3BB3f3f2f', data, 64)
    second = struct.unpack_from('<3f3BB3f3f2f', data, 112)
    assert first == (1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0)
    assert second == (.5, .5, 0, 0, 1, 0, 2, 1, 2, 3, 0, 0, 1, .25, .75)
    assert struct.unpack_from('<8f', data, 160) == (1, 0, 0, 1, 1, 0, 0, -1)
    assert len(data) == 192
print('Independent VVD4 header/weights/positions/UV/tangent decoding passed')
