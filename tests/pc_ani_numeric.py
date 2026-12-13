"""Test-only independent integer-frame oracle; never used by the C++ CLI.

Compare compressed components directly to Source's single-result
ExtractAnimValue rule. Raw quaternion components are outside this oracle.
"""
import math
import struct


def verify_compressed(mdl, ani, animations, output):
    def read(data, fmt, at):
        return struct.unpack_from('<' + fmt, data, at)

    def f32(value):
        return struct.unpack('<f', struct.pack('<f', value))[0]

    def channel(data, pointer, frame, end):
        if pointer is None:
            return 0
        while True:
            assert pointer + 2 <= end
            valid, total = read(data, 'BB', pointer)
            assert 0 < valid <= total and pointer + 2 * (valid + 1) <= end
            if frame < total:
                return read(data, 'h', pointer + 2 * (1 + min(frame, valid - 1)))[0]
            frame -= total
            pointer += 2 * (valid + 1)

    bones, bonebase = read(mdl, 'II', 156)
    _, animbase = read(mdl, 'II', 180)
    _, blocktable = read(mdl, 'II', 352)
    compared = 0
    external = 0
    delta_components = 0
    for item in animations:
        if not item['decoded']:
            continue
        poses = {}
        frame = None
        in_skeleton = False
        for line in (output / item['file']).read_text().splitlines():
            if line == 'skeleton':
                in_skeleton = True
            elif in_skeleton and line == 'end':
                break
            elif in_skeleton and line.startswith('time '):
                frame = int(line.split()[1])
            elif in_skeleton:
                fields = line.split()
                poses[frame, int(fields[0])] = list(map(float, fields[1:]))
        owner = animbase + item['index'] * 100
        sf = read(mdl, 'I', owner + 84)[0]
        for frame in range(item['frames']):
            local_frame = frame
            if sf:
                final = item['frames'] > sf and frame == item['frames'] - 1
                section = item['frames'] // sf + 1 if final else frame // sf
                local_frame = 0 if final else frame % sf
                entry = owner + read(mdl, 'i', owner + 80)[0] + section * 8
                block, index = read(mdl, 'ii', entry)
            else:
                block, index = read(mdl, 'ii', owner + 52)
            if block:
                first, end = read(mdl, 'II', blocktable + block * 8)
                data, record = ani, first + index
            else:
                data, record, end = mdl, owner + index, len(mdl)
            while True:
                bone, flags, following = read(data, 'BBh', record)
                if bone == 255:
                    break
                assert bone < bones
                table = record + 4
                parent = read(mdl, 'i', bonebase + bone * 216 + 4)[0]
                for mask, component, base_offset, scale_offset in [(8, 3, 60, 84), (4, 0, 32, 72)]:
                    if not flags & mask:
                        continue
                    offsets = read(data, 'hhh', table)
                    for axis, offset in enumerate(offsets):
                        sample = channel(data, table + offset if offset else None, local_frame, end)
                        base = 0 if item['delta'] else read(mdl, 'f', bonebase + bone * 216 + base_offset + axis * 4)[0]
                        scale = read(mdl, 'f', bonebase + bone * 216 + scale_offset + axis * 4)[0]
                        expected = f32(base + f32(sample * scale))
                        target_axis = axis
                        if parent == -1 and not item['delta']:
                            if component == 0:
                                target_axis = [1, 0, 2][axis]
                                if axis == 0:
                                    expected = -expected
                            elif axis == 2:
                                expected -= math.pi / 2
                        actual = poses[frame, bone][component + target_axis]
                        assert math.isclose(actual, expected, rel_tol=1e-12, abs_tol=1e-12), (item['name'], frame, bone, component, axis, actual, expected)
                        compared += 1
                        external += bool(block)
                        delta_components += item['delta']
                    table += 6
                if following == 0:
                    break
                record += following
    return compared, external, delta_components
