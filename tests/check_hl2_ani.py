"""Explicit HL2 MDL48 ANI span/animdesc reference fixtures; no animation decoding.
ANI prefix is opaque. Paths are validated as metadata, never opened from MDL.
"""
import math
import pathlib
import struct
import sys


def check_chain(data, start, end, bone_count):
    """Check linked bone records and first RLE span; no pose sampling."""
    def read(fmt, at):
        if not start <= at <= end - struct.calcsize(fmt):
            raise ValueError('animation chain span outside block')
        return struct.unpack_from(fmt, data, at)
    at = start
    seen = set()
    while True:
        bone, flags, following = read('<BBh', at)
        if bone == 255:
            if flags or following or seen:
                raise ValueError('invalid empty animation sentinel')
            return len(seen)
        if bone >= bone_count or bone in seen or flags & ~0x3f:
            raise ValueError('invalid animation bone/flags')
        seen.add(bone)
        if flags & 2 and flags & 32 or flags & 4 and flags & 1 or flags & 8 and flags & 34:
            raise ValueError('conflicting animation flags')
        payload = at + 4
        if flags & 2:
            read('<6B', payload)
        if flags & 32:
            read('<8B', payload)
        if flags & 1:
            read('<6B', payload + (6 if flags & 2 else 0) + (8 if flags & 32 else 0))
        fixed_end = payload + max(
            (6 if flags & 2 else 0) + (8 if flags & 32 else 0) + (6 if flags & 1 else 0),
            (6 if flags & 8 else 0) + (6 if flags & 4 else 0))
        for enabled, ptr in ((flags & 8, payload), (flags & 4, payload + (6 if flags & 8 else 0))):
            if not enabled:
                continue
            for offset in read('<3h', ptr):
                if offset < 0:
                    raise ValueError('negative animation channel offset')
                if offset:
                    if ptr + offset < fixed_end:
                        raise ValueError('animation channel overlaps fixed payload')
                    valid, total = read('<2B', ptr + offset)
                    if not 0 < valid <= total:
                        raise ValueError('invalid animation RLE span')
                    read('<' + 'h' * valid, ptr + offset + 2)
        if following == 0:
            return len(seen)
        if following < fixed_end - at:
            raise ValueError('invalid animation next offset')
        at += following


def check(mdl, ani, stem):
    def need(ok):
        if not ok:
            raise ValueError('HL2 ANI contract differs')
    def read(fmt, at):
        need(0 <= at <= len(mdl) - struct.calcsize(fmt))
        return struct.unpack_from(fmt, mdl, at)
    need(read('<2I', 0) == (0x54534449, 48))
    need(read('<I', 76)[0] == len(mdl))
    name_offset, count, table = read('<3i', 348)
    need(0 < name_offset < len(mdl))
    end = mdl.find(b'\0', name_offset, min(len(mdl), name_offset + 4097))
    need(end >= 0)
    name = mdl[name_offset:end].decode('ascii')
    need(name.lower() == ('models/zombie/' + stem + '.ani').lower())
    need(2 <= count <= 4096 and 0 <= table <= len(mdl) - count * 8)
    need(read('<2i', table) == (0, 0))
    previous = 416  # Observed fixture prefix; not a universal ANI header size.
    for i in range(1, count):
        first, last = read('<2i', table + i * 8)
        need(first == previous and first < last <= len(ani))
        previous = last
    need(previous == len(ani))
    animations, descriptors = read('<2i', 180)
    need(0 <= animations <= 100000 and 0 <= descriptors <= len(mdl) - animations * 100)
    direct = sectioned = external = local = 0
    def reference(owner, block, index):
        nonlocal external, local
        need(0 <= block < count and index >= 0)
        if block:
            first, last = read('<2i', table + block * 8)
            need(index <= last - first - 4)  # Minimum mstudioanim_t header only.
            check_chain(ani, first + index, last, read('<i', 156)[0])
            external += 1
        else:
            read('<4B', owner + index)
            check_chain(mdl, owner + index, len(mdl), read('<i', 156)[0])
            local += 1
        # Runtime resolves block=0 relative to animdesc, including index=0.
        # block=-1 means recompile-required and is rejected by this fixture profile.
    for i in range(animations):
        owner = descriptors + i * 100
        base, name_index, fps, flags, frames = read('<iifii', owner)
        need(owner + base == 0 and math.isfinite(fps) and fps > 0 and 0 < frames <= 1000000)
        name_at = owner + name_index
        need(0 <= name_at < len(mdl))
        need(mdl.find(b'\0', name_at, min(len(mdl), name_at + 4097)) >= 0)
        block, index = read('<2i', owner + 52)
        section_index, section_frames = read('<2i', owner + 80)
        need(section_frames >= 0)
        if section_frames:
            sectioned += 1
            n = frames // section_frames + 2
            at = owner + section_index
            need(n <= 100000 and 0 <= at <= len(mdl) - n * 8)
            # Only sections selected by runtime frame lookup are meaningful;
            # reserved entries may be zero or carry unused values.
            last = frames - 2 if frames > section_frames else frames - 1
            used = set(range(last // section_frames + 1)) if last >= 0 else set()
            if frames > section_frames:
                used.add(frames // section_frames + 1)
            for s in sorted(used):
                reference(owner, *read('<2i', at + s * 8))
        else:
            direct += 1
            reference(owner, block, index)
    return count - 1, direct, sectioned, external, local


# Small structural negatives exercise branches not guaranteed by real fixtures.
for bad in (bytes([1, 0, 0, 0]), bytes([0, 64, 0, 0]),
            bytes([0, 0, 2, 0]), bytes([255, 1, 0, 0]),
            bytes([0, 8, 0, 0, 6, 0, 0, 0, 0, 0, 2, 1, 0, 0]),
            bytes([0, 8, 0, 0, 2, 0, 0, 0, 0, 0]),
            bytes([0, 1, 4, 0, 1, 0, 0, 0, 0, 0]),
            bytes([0, 0, 4, 0, 255, 0, 0, 0])):
    try:
        check_chain(bad, 0, len(bad), 1)
    except ValueError:
        continue
    raise AssertionError('bad animation chain accepted')
assert check_chain(bytes([255, 0, 0, 0]), 0, 4, 1) == 0
assert check_chain(bytes([0, 0, 0, 0]), 0, 4, 1) == 1

root = pathlib.Path(sys.argv[1]) / 'hl2-model'
for stem in ('classic', 'classic_torso', 'fast', 'poison'):
    mdl = (root / (stem + '.mdl')).read_bytes()
    ani = (root / (stem + '.ani')).read_bytes()
    print(stem, '(blocks, direct, sectioned, external refs, local refs):', check(mdl, ani, stem))
    _, _, table = struct.unpack_from('<3i', mdl, 348)
    mutations = [(mdl, ani[:-1]), (mdl[:359], ani)]
    for offset, value in [(348, 0x7fffffff), (352, 4097), (356, 0x7fffffff),
                          (table + 8, -1), (table + 12, len(ani) + 1)]:
        changed = bytearray(mdl)
        struct.pack_into('<i', changed, offset, value)
        mutations.append((changed, ani))
    changed = bytearray(mdl)
    name_offset = struct.unpack_from('<i', mdl, 348)[0]
    changed[name_offset] = ord('/')
    mutations.append((changed, ani))
    animations, descriptors = struct.unpack_from('<2i', mdl, 180)
    assert animations > 0
    block_count = struct.unpack_from('<i', mdl, 352)[0]
    for offset, value in [(descriptors + 52, block_count), (descriptors + 56, 0x7fffffff),
                          (descriptors + 84, -1), (184, 0x7fffffff)]:
        changed = bytearray(mdl)
        struct.pack_into('<i', changed, offset, value)
        mutations.append((changed, ani))
    changed = bytearray(mdl)
    struct.pack_into('<2i', changed, descriptors + 52, 0, 0)
    mutations.append((changed, ani))
    for i in range(animations):
        owner = descriptors + i * 100
        frames = struct.unpack_from('<i', mdl, owner + 16)[0]
        section_index, section_frames = struct.unpack_from('<2i', mdl, owner + 80)
        if section_frames and frames > section_frames:
            changed = bytearray(mdl)
            last_section = frames // section_frames + 1
            struct.pack_into('<i', changed, owner + section_index + last_section * 8, block_count)
            mutations.append((changed, ani))
            break
    for pair in mutations:
        try:
            check(*pair, stem)
        except ValueError:
            continue
        raise AssertionError('corruption accepted')
