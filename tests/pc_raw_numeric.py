"""Test-only raw payload oracle. Compares rotations as matrices, not Euler branches.

Reads local MDL payloads independently; never called by the delivered CLI.
Uses the tool's documented normalized double decode, not Source float parity.
"""
import math
import struct


def verify_raw(mdl, animations, output):
    def read(fmt, at):
        return struct.unpack_from('<' + fmt, mdl, at)

    def matrix(q):
        x, y, z, w = q
        length = math.sqrt(sum(v*v for v in q))
        x, y, z, w = (v/length for v in q)
        return (1-2*(y*y+z*z), 2*(x*y-z*w), 2*(x*z+y*w),
                2*(x*y+z*w), 1-2*(x*x+z*z), 2*(y*z-x*w),
                2*(x*z-y*w), 2*(y*z+x*w), 1-2*(x*x+y*y))

    bones, bonebase = read('II', 156)
    _, animbase = read('II', 180)
    rotations = positions = wide_count = delta_count = 0
    for item in animations:
        if not item['decoded']:
            continue
        poses = {}
        active = False
        for line in (output/item['file']).read_text().splitlines():
            if line == 'skeleton':
                active = True
            elif active and line == 'end':
                break
            elif active and line.startswith('time '):
                frame = int(line.split()[1])
            elif active:
                values = line.split()
                poses[frame, int(values[0])] = list(map(float, values[1:]))
        owner = animbase + item['index']*100
        sf = read('I', owner+84)[0]
        for frame in range(item['frames']):
            if sf:
                last = item['frames'] > sf and frame == item['frames']-1
                section = item['frames']//sf+1 if last else frame//sf
                entry = owner+read('i', owner+80)[0]+section*8
                block, index = read('ii', entry)
            else:
                block, index = read('ii', owner+52)
            assert block == 0, 'raw oracle currently requires local records'
            record = owner+index
            while True:
                bone, flags, following = read('BBh', record)
                if bone == 255:
                    break
                assert bone < bones
                payload = record+4
                # Mixed raw/compressed records are rejected by the C++ profile.
                assert not (flags & 12 and flags & 35)
                if flags & 12:
                    payload += (6 if flags & 8 else 0)+(6 if flags & 4 else 0)
                root = read('i', bonebase+bone*216+4)[0] == -1 and not item['delta']
                pose = poses[frame, bone]
                if flags & 34:
                    wide = bool(flags & 32)
                    bits = int.from_bytes(mdl[payload:payload+(8 if wide else 6)], 'little')
                    if wide:
                        xyz = [(((bits >> (axis*21)) & 0x1fffff)-1048576)/1048576.5 for axis in range(3)]
                        negative = bits >> 63
                    else:
                        xyz = [(bits & 65535)/32768-1, ((bits >> 16) & 65535)/32768-1,
                               ((bits >> 32) & 32767)/16384-1]
                        negative = bits >> 47
                    w = math.sqrt(max(0, 1-sum(v*v for v in xyz)))*(-1 if negative else 1)
                    expected = matrix((*xyz, w))
                    rx, ry, rz = pose[3:]
                    # Undo only the documented absolute root coordinate rotation.
                    rz += math.pi/2 if root else 0
                    cx, sx = math.cos(rx), math.sin(rx)
                    cy, sy = math.cos(ry), math.sin(ry)
                    cz, sz = math.cos(rz), math.sin(rz)
                    actual = (cz*cy, cz*sy*sx-sz*cx, cz*sy*cx+sz*sx,
                              sz*cy, sz*sy*sx+cz*cx, sz*sy*cx-cz*sx,
                              -sy, cy*sx, cy*cx)
                    assert max(abs(a-b) for a, b in zip(actual, expected)) < 1e-7, (item['index'], frame, bone, max(abs(a-b) for a,b in zip(actual, expected)), pose[3:], xyz, w)
                    rotations += 1
                    wide_count += wide
                    delta_count += item['delta']
                    payload += 8 if wide else 6
                if flags & 1:
                    x, y, z = read('eee', payload)
                    expected = (y, -x, z) if root else (x, y, z)
                    assert all(abs(a-b) < 1e-12 for a, b in zip(pose[:3], expected)), (item['index'], frame, bone)
                    positions += 1
                if following == 0:
                    break
                assert following > 0
                record += following
    return rotations, positions, wide_count, delta_count
