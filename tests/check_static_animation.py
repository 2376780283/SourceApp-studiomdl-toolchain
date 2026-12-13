"""Independent synthetic Quaternion64/half-position pose recovery checks."""
import importlib.util
from pathlib import Path
import struct
import sys
import math
sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location('extract', sys.argv[1])
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)
data = bytearray(256)
# desc at zero, local raw record at 100. Quaternion64 identity.
struct.pack_into('<BBH', data, 100, 0, 33, 0)
bits = 1048576 | (1048576 << 21) | (1048576 << 42)
struct.pack_into('<Q3e', data, 104, bits, 1, 2, 3)
animations = [{'frames': 1, 'block': 0, 'sections': [], 'flags': 0, '_offset': 0, 'index': 100}]
files = m._helper.recover(m.Reader(data), 0, [('root', -1)], [(0,0,0,0,0,0)], animations)
line = files['animation_0.smd'].split('time 0\n')[1].splitlines()[0].split()
values = list(map(float, line[1:]))
assert values[:3] == [2, -1, 3]
assert abs(values[3]) < 1e-10 and abs(values[4]) < 1e-10
assert abs(values[5] + math.pi/2) < 1e-10
struct.pack_into('<H', data, 102, 4)
try:
    m._helper.recover(m.Reader(data), 0, [('root', -1)], [(0,0,0,0,0,0)], animations)
except ValueError:
    pass
else:
    raise AssertionError('overlapping chain accepted')
# Five section entries; the special last-frame section has a distinct position.
section_data = bytearray(512)
struct.pack_into('<i', section_data, 84, 2)
sections = []
for i in range(4):
    at = 100 + i*20
    struct.pack_into('<BBH3e', section_data, at, 0, 1, 0, i+1, 0, 0)
    sections.append({'block': 0, 'index': at})
clip = dict(frames=5, block=0, sections=sections, flags=0, _offset=0, index=100, sectionFrames=2)
result = m._helper.recover(m.Reader(section_data), 0, [('root', -1)], [(0,0,0,0,0,0)], [clip])
text = result['animation_0.smd']
assert text.count('time ') == 5
last = text.split('time 4\n')[1].splitlines()[0].split()
assert float(last[2]) == -4  # section 3, not ordinary section 2
bad = dict(clip, sections=sections[:2])
try:
    m._helper.recover(m.Reader(section_data), 0, [('root', -1)], [(0,0,0,0,0,0)], [bad])
except ValueError:
    pass
else:
    raise AssertionError('truncated section table accepted')
external = [dict(s) for s in sections]
external[0]['block'] = 1
bad = dict(clip, sections=external)
assert not m._helper.recover(m.Reader(section_data), 0, [('root', -1)], [(0,0,0,0,0,0)], [bad])
# A sectioned request exceeding the pose budget must fail before expansion.
big = dict(clip, frames=5000, sectionFrames=2, sections=[{'block': 0, 'index': 100}]*2502)
try:
    m._helper.recover(m.Reader(section_data), 0, [('root', -1)]*201, [(0,0,0,0,0,0)]*201, [big])
except ValueError as error:
    assert str(error) == 'animation pose budget exceeded'
else:
    raise AssertionError('pose budget ignored')
# Singular quaternion around Y: compare the resulting Euler rotation matrix.
singular = bytearray(256)
struct.pack_into('<BBH', singular, 100, 0, 2, 0)
qy = round(math.sqrt(0.5)*32768+32768)
struct.pack_into('<3H', singular, 104, 32768, qy, 16384)
clip = dict(frames=1, block=0, sections=[], flags=0, _offset=0, index=100)
result = m._helper.recover(m.Reader(singular), 0, [('child', 0)], [(0,0,0,0,0,0)], [clip])
values = list(map(float, result['animation_0.smd'].split('time 0\n')[1].splitlines()[0].split()[1:]))
assert abs(values[4] - 2*math.asin((qy-32768)/32768)) < 1e-7
# Delta defaults are identity, including unanimated bones; no root Z90 shift.
delta_data = bytearray(256)
struct.pack_into('<BBH3e', delta_data, 100, 0, 17, 0, 1, 2, 3)
delta_clip = dict(frames=1, block=0, sections=[], flags=4, _offset=0, index=100)
result = m._helper.recover(m.Reader(delta_data), 0, [('root', -1), ('child', 0)], [(9,8,7,1,2,3)]*2, [delta_clip])
lines = result['animation_0.smd'].split('time 0\n')[1].splitlines()
assert list(map(float, lines[0].split()[1:])) == [1,2,3,0,0,0]
assert list(map(float, lines[1].split()[1:])) == [0]*6
assert delta_clip['delta'] and delta_clip['coordinateSpace'] == 'engine local delta'
delta_data[101] = 1
try:
    m._helper.recover(m.Reader(delta_data), 0, [('root', -1)], [(0,)*6], [delta_clip])
except ValueError as error:
    assert str(error) == 'animation bone delta flag differs from descriptor'
else:
    raise AssertionError('delta flag mismatch accepted')
# Integer-frame runs: 1/1 advances; explicit 1/3 repeats a constant.
rle = struct.pack('<BBhhBBh', 2, 4, -32768, 32767, 1, 3, -7)
assert m._helper.decode_channel(m.Reader(b'xx'+rle), 2, 7) == [-32768,32767,32767,32767,-7,-7,-7]
assert m._helper.decode_channel(m.Reader(b''), 0, 3) == [0,0,0]
consecutive = struct.pack('<BBhBBhBBh', 1,1,4, 1,1,8, 1,1,-2)
assert m._helper.decode_channel(m.Reader(b'xx'+consecutive), 2, 3) == [4,8,-2]
for payload in (b'\0\1', b'\2\1', b'\1\2\0'):
    try:
        m._helper.decode_channel(m.Reader(b'xx'+payload), 2, 2)
    except ValueError:
        pass
    else:
        raise AssertionError('malformed RLE accepted')
# Local three-frame compressed rotation + position, distinct scales/bases.
compressed = bytearray(512)
struct.pack_into('<3f', compressed, 32, 10,20,30)
struct.pack_into('<3f', compressed, 60, 0.1,0.2,0.3)
struct.pack_into('<3f', compressed, 72, 0.5,1,2)
struct.pack_into('<3f', compressed, 84, 0.25,0.5,1)
struct.pack_into('<BBH', compressed, 216, 0, 12, 0)
for table, target in ((220, 240), (226, 270)):
    struct.pack_into('<3H', compressed, table, target-table, 0, 0)
    struct.pack_into('<BB3h', compressed, target, 3,3,1,2,3)
clip = dict(frames=3, block=0, sections=[], flags=0, _offset=100, index=116)
result = m._helper.recover(m.Reader(compressed), 0, [('root', -1)], [(20,-10,30,0.1,0.2,0.3-math.pi/2)], [clip])
text = result['animation_0.smd']
for frame in range(3):
    values = list(map(float, text.split(f'time {frame}\n')[1].splitlines()[0].split()[1:]))
    assert values[:3] == [20,-(10+(frame+1)*0.5),30]
    assert values[3] == m._helper.binary32(struct.unpack_from('<f',compressed,60)[0]+(frame+1)*0.25)
compressed[217] = 28
clip = dict(frames=3, block=0, sections=[], flags=4, _offset=100, index=116)
result = m._helper.recover(m.Reader(compressed), 0, [('root', -1)], [(9,)*6], [clip])
values = list(map(float, result['animation_0.smd'].split('time 2\n')[1].splitlines()[0].split()[1:]))
assert values == [1.5,0,0,0.75,0,0]
struct.pack_into('<H', compressed, 220, 2)
try:
    m._helper.recover(m.Reader(compressed), 0, [('root', -1)], [(0,)*6], [clip])
except ValueError as error:
    assert str(error) == 'animation channel overlaps pointer table'
else:
    raise AssertionError('overlapping channel accepted')
# Compressed sections: frames 0..3 in two ordinary sections, frame 4
# in the dedicated final section. Ordinary section 2 is intentionally absent.
sectioned = bytearray(1024)
struct.pack_into('<i', sectioned, 84, 2)
struct.pack_into('<3f', sectioned, 472, 1,1,1)  # bonebase 400 + position scale
entries = []
for i, samples in enumerate(((1,2), (3,4), (), (5,))):
    record = 600+i*40
    entries.append({'block': 0, 'index': record if samples else 0})
    if not samples:
        continue
    struct.pack_into('<BBH3H', sectioned, record, 0,4,0,6,0,0)
    struct.pack_into('<BB'+'h'*len(samples), sectioned, record+10, len(samples),len(samples),*samples)
section_clip = dict(frames=5, block=0, sections=entries, flags=0, _offset=0, index=600, sectionFrames=2)
result = m._helper.recover(m.Reader(sectioned), 400, [('root',-1)], [(0,)*6], [section_clip])
for frame in range(5):
    values = list(map(float, result['animation_0.smd'].split(f'time {frame}\n')[1].splitlines()[0].split()[1:]))
    assert values[:3] == [0,-float(frame+1),0]
# No ordinary tail-section sample may be demanded for a dedicated final frame.
try:
    m._helper.binary32(1e100)
except ValueError:
    pass
else:
    raise AssertionError('binary32 overflow accepted')
struct.pack_into('<h', compressed, 220, -1)
try:
    m._helper.recover(m.Reader(compressed), 0, [('root', -1)], [(0,)*6], [clip])
except ValueError as error:
    assert str(error) == 'negative animation channel offset'
else:
    raise AssertionError('negative channel offset accepted')
# Raw-position plus compressed-position flags are an unsupported conflict.
compressed[217] = 29
assert not m._helper.recover(m.Reader(compressed), 0, [('root', -1)], [(0,)*6], [clip])
assert not clip['decoded'] and 'file' not in clip
assert 'conflicting' in clip['decodeDiagnostic']
external_clip = dict(frames=2, block=1, sections=[], flags=0, _offset=0, index=0)
assert not m._helper.recover(m.Reader(b''), 0, [], [], [external_clip])
assert 'external ANI' in external_clip['decodeDiagnostic']
print('Raw/Delta, multi-frame compressed channels and section contracts passed')
