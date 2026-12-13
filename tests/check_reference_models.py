"""Independent bounded reader of supplied legacy-profile reference model groups.
Not an engine test or a general Source parser; no ANI/PHY/material dependencies.
"""
import pathlib
import struct
import sys


def check(mdl, vvd, vtx, profile):
    def need(ok):
        if not ok:
            raise ValueError('reference model contract differs')
    def read(data, fmt, at):
        size = struct.calcsize(fmt)
        if at < 0 or at > len(data) - size:
            raise ValueError('span outside file')
        return struct.unpack_from(fmt, data, at)
    def array(data, at, count, stride, limit=1000000):
        need(0 <= count <= limit and at >= 0 and at <= len(data) - count * stride)
        return range(count)
    magic, version, checksum = read(mdl, '<3I', 0)
    need(magic == 0x54534449 and version in (48, 49))
    need(read(mdl, '<I', 76)[0] == len(mdl))
    bones = read(mdl, '<i', 156)[0]
    need(0 < bones <= 128)
    vh = read(vvd, '<16I', 0)
    need(vh[:4] == (0x56534449, 4, checksum, 1) and vh[12] == 0)
    array(vvd, vh[14], vh[4], 48)
    array(vvd, vh[15], vh[4], 16)
    header = read(vtx, '<iiHH6I', 0)
    need(header[0] == 7 and header[5] == checksum and header[6] == 1)
    bodies, body_offset = read(mdl, '<2i', 232)
    need(bodies == header[8])
    # Fixture-specific layout evidence: flags alone do NOT identify these files.
    expected_version, group_stride, strip_stride = profile
    need(version == expected_version)
    total_vertices = triangles = meshes = 0
    for b in array(mdl, body_offset, bodies, 16, 128):
        body = body_offset + b * 16
        _, models, _, offset = read(mdl, '<4i', body)
        array(vtx, header[9], bodies, 8, 128)
        vb = header[9] + b * 8
        vn, vo = read(vtx, '<2i', vb)
        need(vn == models)
        # Supplied models use legacy 148-byte model records, even MDL49.
        for m in array(mdl, body + offset, models, 148, 128):
            model = body + offset + m * 148
            nm, mo, nv, vertex_bytes, tangent_bytes = read(mdl, '<5i', model + 72)
            need(vertex_bytes == total_vertices * 48 and tangent_bytes == total_vertices * 16)
            array(vtx, vb + vo, models, 8, 128)
            vm = vb + vo + m * 8
            lods, lo = read(vtx, '<2i', vm)
            need(lods == 1)
            lod = vm + lo
            mn, mesh_offset = read(vtx, '<2i', lod)
            need(mn == nm)
            array(vtx, lod + mesh_offset, nm, 9, 32768)
            covered = 0
            for j in array(mdl, model + mo, nm, 116, 32768):
                mesh = model + mo + j * 116
                material, owner, count, first = read(mdl, '<4i', mesh)
                need(mesh + owner == model and first == covered and 0 <= count <= nv - covered)
                textures = read(mdl, '<i', 204)[0]
                need(0 <= material < textures)
                optimized = lod + mesh_offset + j * 9
                groups, go, flags = read(vtx, '<2iB', optimized)
                need(flags == 0)  # Explicit reference legacy profile only.
                for g in array(vtx, optimized + go, groups, group_stride, 100000):
                    group = optimized + go + g * group_stride
                    nvert, vertoff, ni, io, ns, so, gf = read(vtx, '<6iB', group)
                    need(gf == 2)
                    array(vtx, group + vertoff, nvert, 9)
                    array(vtx, group + io, ni, 2)
                    palette = {}
                    for s in array(vtx, group + so, ns, strip_stride, 100000):
                        strip = group + so + s * strip_stride
                        n, start, vc, firstv, blend, sf, changes, bo = read(vtx, '<4ihB2i', strip)
                        need(sf in (1, 2) and (sf != 1 or n % 3 == 0) and 0 <= start <= ni and 0 <= n <= ni-start)
                        need(0 <= firstv <= nvert and 0 <= vc <= nvert-firstv and 0 <= blend <= 3)
                        for k in array(vtx, strip + bo, changes, 8, 128):
                            slot, bone = read(vtx, '<2i', strip + bo + k * 8)
                            need(0 <= slot < 128 and (bone == -1 or 0 <= bone < bones))
                            if bone == -1:
                                palette.pop(slot, None)
                            else:
                                palette[slot] = bone
                        for k in range(start, start + n):
                            index = read(vtx, '<H', group + io + k * 2)[0]
                            need(firstv <= index < firstv + vc)
                            weights, nw, original, slots = read(vtx, '<3sBH3s', group + vertoff + index * 9)
                            need(original < count and 1 <= nw <= 3)
                            vertex = read(vvd, '<3f3BB', vh[14] + (total_vertices + first + original) * 48)
                            need(vertex[6] == nw)
                            for w in range(nw):
                                need(weights[w] < nw and slots[w] in palette)
                                need(palette[slots[w]] == vertex[3 + weights[w]])
                        triangles += n // 3 if sf == 1 else max(0, n - 2)
                    for k in range(ni):
                        index = read(vtx, '<H', group + io + k * 2)[0]
                        need(index < nvert)
                    for k in range(nvert):
                        weights, nw, original, slots = read(vtx, '<3sBH3s', group + vertoff + k * 9)
                        need(original < count and 1 <= nw <= 3)
                        vertex = read(vvd, '<3f3BB', vh[14] + (total_vertices + first + original) * 48)
                        need(vertex[6] == nw)
                        for w in range(nw):
                            need(weights[w] < nw and vertex[3 + weights[w]] < bones)
                covered += count
                meshes += 1
            need(covered == nv)
            total_vertices += nv
    need(total_vertices == vh[4])
    return version, bodies, meshes, total_vertices, triangles


root = pathlib.Path(sys.argv[1])
for folder, name, profile in [('csgo-model', 'mika_v2', (49, 33, 35)), ('example-model', 'tm_phoenix', (48, 25, 27))]:
    base = root / folder / name
    data = [base.with_suffix(suffix).read_bytes() for suffix in ('.mdl', '.vvd', '.dx90.vtx')]
    print(name, check(*data, profile))
    mutations = []
    for file, offset, value in [(0, 8, 0), (0, 236, 0x7fffffff), (1, 56, 0x7fffffff), (2, 32, 0x7fffffff)]:
        bad = list(data)
        changed = bytearray(bad[file])
        struct.pack_into('<I', changed, offset, value)
        bad[file] = changed
        mutations.append(bad)
    # Locate the first palette update independently for a valid-range wrong-bone mutation.
    tx = data[2]
    body = struct.unpack_from('<I', tx, 32)[0]
    model = body + struct.unpack_from('<i', tx, body + 4)[0]
    lod = model + struct.unpack_from('<i', tx, model + 4)[0]
    mesh = lod + struct.unpack_from('<i', tx, lod + 4)[0]
    group = mesh + struct.unpack_from('<i', tx, mesh + 4)[0]
    strip = group + struct.unpack_from('<i', tx, group + 20)[0]
    changes, offset = struct.unpack_from('<2i', tx, strip + 19)
    assert changes > 0
    state = strip + offset
    bone = struct.unpack_from('<i', tx, state + 4)[0]
    bone_count = struct.unpack_from('<i', data[0], 156)[0]
    changed = bytearray(tx)
    struct.pack_into('<i', changed, state + 4, (bone + 1) % bone_count)
    mutations.append([data[0], data[1], changed])
    mutations.append([data[0], data[1], data[2][:36]])
    for bad in mutations:
        try:
            check(*bad, profile)
        except ValueError:
            continue
        raise AssertionError('corruption accepted')
