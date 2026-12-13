#!/usr/bin/env python3
"""Bounded geometry-only extraction, explicit MDL48/model148/VTX25/27 profile.
Not a full decompiler. No animation, PHY, Flex or material file extraction.
"""
import argparse
import json
import math
from pathlib import Path
import struct
import subprocess
import tempfile
import importlib.util

_helper_spec = importlib.util.spec_from_file_location('pc_static_animation', Path(__file__).with_name('pc_static_animation.py'))
_helper = importlib.util.module_from_spec(_helper_spec)
_helper_spec.loader.exec_module(_helper)


class Reader:
    def __init__(self, data):
        self.data = data

    def span(self, at, count, stride=1):
        if not 0 <= count <= 1000000 or at < 0 or at + count * stride > len(self.data):
            raise ValueError('span outside input')

    def get(self, fmt, at):
        self.span(at, struct.calcsize(fmt))
        return struct.unpack_from(fmt, self.data, at)

    def integer(self, at):
        return self.get('<i', at)[0]

    def relative(self, owner, field):
        at = owner + self.integer(field)
        self.span(at, 0)
        return at

    def text(self, at, limit=4096):
        self.span(at, 1)
        end = self.data.find(b'\0', at, min(len(self.data), at + limit + 1))
        if end < 0:
            raise ValueError('unterminated string')
        value = self.data[at:end].decode('utf-8', errors='strict')
        if any(ord(c) < 32 or c == '"' for c in value):
            raise ValueError('unrepresentable SMD name')
        return value


def extract(mdl, vvd, vtx):
    if sum(map(len, (mdl, vvd, vtx))) > 64 * 1024 * 1024:
        raise ValueError('input byte budget exceeded')
    md, vd, tx = map(Reader, (mdl, vvd, vtx))
    if md.get('<2I', 0) != (0x54534449, 48) or md.integer(76) != len(mdl):
        raise ValueError('requires explicit MDL48/model148 profile')
    checksum = md.get('<I', 8)[0]
    if vd.get('<4I', 0) != (0x56534449, 4, checksum, 1) or vd.integer(48):
        raise ValueError('requires VVD4 one LOD without fixups')
    if tx.integer(0) != 7 or tx.get('<I', 16)[0] != checksum or tx.integer(20) != 1:
        raise ValueError('VTX companion differs')
    bones, bonebase = md.get('<2i', 156)
    if not 0 < bones <= 128:
        raise ValueError('bone budget exceeded')
    md.span(bonebase, bones, 216)
    nodes, poses, local_matrices, disk_inverses = [], [], [], []
    bone_names = set()
    for b in range(bones):
        at = bonebase + b * 216
        parent = md.integer(at + 4)
        if parent < -1 or parent >= bones or parent == b:
            raise ValueError('invalid bone parent')
        name = md.text(md.relative(at, at))
        if not name or name.casefold() in bone_names:
            raise ValueError('empty or duplicate bone name')
        bone_names.add(name.casefold())
        nodes.append((name, parent))
        values = md.get('<3f', at + 32) + md.get('<3f', at + 60)
        if not all(map(math.isfinite, values)):
            raise ValueError('nonfinite bind pose')
        x, y, z, rx, ry, rz = values
        sx, cx = math.sin(rx/2), math.cos(rx/2)
        sy, cy = math.sin(ry/2), math.cos(ry/2)
        sz, cz = math.sin(rz/2), math.cos(rz/2)
        q = (sx*cy*cz-cx*sy*sz, cx*sy*cz+sx*cy*sz,
             cx*cy*sz-sx*sy*cz, cx*cy*cz+sx*sy*sz)
        disk_q = md.get('<4f', at + 44)
        inverse = md.get('<12f', at + 96)
        if not all(map(math.isfinite, disk_q + inverse)) or abs(sum(v*v for v in disk_q)-1) > 1e-5 or abs(abs(sum(a*b for a, b in zip(q, disk_q)))-1) > 1e-5:
            raise ValueError('bind quaternion differs from Euler')
        qx, qy, qz, _ = q
        qw = q[3]
        local_matrices.append((1-2*(qy*qy+qz*qz), 2*(qx*qy-qz*qw), 2*(qx*qz+qy*qw), x,
                               2*(qx*qy+qz*qw), 1-2*(qx*qx+qz*qz), 2*(qy*qz-qx*qw), y,
                               2*(qx*qz-qy*qw), 2*(qy*qz+qx*qw), 1-2*(qx*qx+qy*qy), z))
        disk_inverses.append(inverse)
        # Inverse default Source +Z90; child poses remain local.
        poses.append((y, -x, z, rx, ry, rz - math.pi / 2) if parent == -1 else values)
    for b in range(bones):
        seen = set()
        while b != -1:
            if b in seen:
                raise ValueError('bone cycle')
            seen.add(b)
            b = nodes[b][1]
    globals_ = {}
    def global_matrix(b):
        if b in globals_:
            return globals_[b]
        local = local_matrices[b]
        parent = nodes[b][1]
        if parent == -1:
            result = local
        else:
            p = global_matrix(parent)
            result = tuple(sum(p[r*4+k]*local[k*4+c] for k in range(3)) +
                           (p[r*4+3] if c == 3 else 0)
                           for r in range(3) for c in range(4))
        globals_[b] = result
        return result
    maximum_bind_error = 0
    for b in range(bones):
        g = global_matrix(b)
        expected = tuple(g[c*4+r] if c < 3 else
                         -sum(g[k*4+r]*g[k*4+3] for k in range(3))
                         for r in range(3) for c in range(4))
        error = max(abs(a-z)/(1+abs(z)) for a, z in zip(disk_inverses[b], expected))
        maximum_bind_error = max(maximum_bind_error, error)
        if error > 1e-4:
            raise ValueError('poseToBone differs from recovered bind hierarchy')
    textures, texturebase = md.get('<2i', 204)
    md.span(texturebase, textures, 64)
    if not 0 < textures <= 32768:
        raise ValueError('material budget exceeded')
    names = [md.text(md.relative(texturebase + i * 64, texturebase + i * 64), 259) for i in range(textures)]
    for name in names:
        if not name or any(c.isspace() for c in name) or any(s in name for s in ('//', '/*')) or name.lower() in ('end', 'null.bmp', 'null.tga', 'debug/debugempty'):
            raise ValueError('material outside PC SMD profile')
    refs, families, skin = md.get('<3i', 220)
    if refs <= 0 or families <= 0:
        raise ValueError('missing skin table')
    md.span(skin, refs * families, 2)
    vertices = vd.integer(16)
    if not 0 <= vertices <= 1000000:
        raise ValueError('vertex budget exceeded')
    vertexbase = vd.integer(56)
    vd.span(vertexbase, vertices, 48)
    bodies, bodybase = md.get('<2i', 232)
    if not 0 < bodies <= 128 or tx.integer(28) != bodies:
        raise ValueError('body count differs')
    md.span(bodybase, bodies, 16)
    optbase = tx.relative(0, 32)
    tx.span(optbase, bodies, 8)
    files, triangle_count, work, output_bytes, model_count = {}, 0, 0, 0, 0
    for b in range(bodies):
        body = bodybase + b * 16
        models = md.integer(body + 4)
        if not 0 < models <= 128 or tx.integer(optbase + b * 8) != models:
            raise ValueError('model count differs')
        modelbase = md.relative(body, body + 12)
        optimizedbase = tx.relative(optbase + b * 8, optbase + b * 8 + 4)
        md.span(modelbase, models, 148)
        tx.span(optimizedbase, models, 8)
        model_count += models
        if model_count > 128:
            raise ValueError('aggregate model budget exceeded')
        for model_index in range(models):
            model = modelbase + model_index * 148
            nm, mo, nv, vb = md.get('<4i', model + 72)
            if vb < 0 or vb % 48 or nv < 0 or vb // 48 + nv > vertices:
                raise ValueError('model VVD range differs')
            md.span(model + mo, nm, 116)
            optimized = optimizedbase + model_index * 8
            if tx.integer(optimized) != 1:
                raise ValueError('multiple LODs unsupported')
            lod = tx.relative(optimized, optimized + 4)
            if tx.integer(lod) != nm:
                raise ValueError('mesh count differs')
            meshes = tx.relative(lod, lod + 4)
            tx.span(meshes, nm, 9)
            model_text_bytes = 0
            lines = ['version 1', 'nodes']
            lines += [f'{i} "{name}" {parent}' for i, (name, parent) in enumerate(nodes)]
            lines += ['end', 'skeleton', 'time 0']
            lines += [str(i) + ' ' + ' '.join(format(v, '.17g') for v in p) for i, p in enumerate(poses)]
            lines += ['end', 'triangles']
            model_text_bytes = sum(len(line.encode('utf-8')) + 1 for line in lines)
            covered = 0
            for m in range(nm):
                mesh = model + mo + m * 116
                material, owner, count, first = md.get('<4i', mesh)
                if mesh + owner != model or first != covered or not 0 <= material < refs or not 0 <= first <= nv or not 0 <= count <= nv - first:
                    raise ValueError('mesh range differs')
                covered += count
                material = md.get('<H', skin + material * 2)[0]
                if material >= textures:
                    raise ValueError('skin material differs')
                om = meshes + m * 9
                ng, go, flags = tx.get('<2iB', om)
                if flags != 0:
                    raise ValueError('requires VTX25/27 profile')
                tx.span(om + go, ng, 25)
                work += ng
                if work > 1000000:
                    raise ValueError('work budget exceeded')
                for g in range(ng):
                    group = om + go + g * 25
                    nvert, vo, ni, io, ns, so, gf = tx.get('<6iB', group)
                    if gf != 2:
                        raise ValueError('unsupported strip group')
                    tx.span(group + vo, nvert, 9)
                    tx.span(group + io, ni, 2)
                    tx.span(group + so, ns, 27)
                    work += ns
                    if work > 1000000:
                        raise ValueError('work budget exceeded')
                    palette = {}
                    for s in range(ns):
                        strip = group + so + s * 27
                        n, start, vc, fv, _, sf = tx.get('<4ihB', strip)
                        if start < 0 or n < 0 or start + n > ni or fv < 0 or vc < 0 or fv + vc > nvert or sf not in (1, 2) or (sf == 1 and n % 3):
                            raise ValueError('strip range differs')
                        changes, change_offset = tx.get('<2i', strip + 19)
                        if not 0 <= changes <= 128:
                            raise ValueError('palette change budget exceeded')
                        tx.span(strip + change_offset, changes, 8)
                        for k in range(changes):
                            slot, bone = tx.get('<2i', strip + change_offset + k * 8)
                            if not 0 <= slot < 128 or not -1 <= bone < bones:
                                raise ValueError('invalid hardware bone palette')
                            if bone == -1:
                                palette.pop(slot, None)
                            else:
                                palette[slot] = bone
                        work += n + changes
                        if work > 1000000:
                            raise ValueError('work budget exceeded')
                        indices = tx.get('<' + 'H' * n, group + io + start * 2)
                        if any(i < fv or i >= fv + vc for i in indices):
                            raise ValueError('strip vertex differs')
                        tris = (indices[i:i+3] for i in range(0, n, 3)) if sf == 1 else ((indices[i-1], indices[i-2], indices[i]) if i % 2 else (indices[i-2], indices[i-1], indices[i]) for i in range(2, n))
                        for tri in tris:
                            if len(set(tri)) < 3:
                                continue
                            triangle_count += 1
                            if triangle_count > 80000:
                                raise ValueError('triangle budget exceeded')
                            model_text_bytes += len(names[material].encode('utf-8')) + 1
                            if output_bytes + model_text_bytes > 64 * 1024 * 1024:
                                raise ValueError('output text budget exceeded')
                            lines.append(names[material])
                            for index in tri:
                                optimized_vertex = group + vo + index * 9
                                weight_ids = tx.get('<3B', optimized_vertex)
                                optimized_count = tx.get('<B', optimized_vertex + 3)[0]
                                slots = tx.get('<3B', optimized_vertex + 6)
                                original = tx.get('<H', optimized_vertex + 4)[0]
                                if original >= count:
                                    raise ValueError('original vertex differs')
                                at = vertexbase + vb + (first + original) * 48
                                weights = vd.get('<3f', at)
                                boneids = vd.get('<3B', at + 12)
                                nw = vd.get('<B', at + 15)[0]
                                values = vd.get('<8f', at + 16)
                                if optimized_count != nw or not 1 <= nw <= 3 or any(weight_ids[k] >= nw or palette.get(slots[k]) != boneids[weight_ids[k]] for k in range(nw)):
                                    raise ValueError('VTX palette differs from VVD influences')
                                if len(set(boneids[:nw])) != nw:
                                    raise ValueError('duplicate VVD bone influence')
                                if not 1 <= nw <= 3 or not all(map(math.isfinite, weights + values)) or any(not 0 <= w <= 1 for w in weights[:nw]) or abs(sum(weights[:nw]) - 1) > 0.0001 or any(i >= bones for i in boneids[:nw]):
                                    raise ValueError('invalid VVD vertex')
                                x, y, z, nx, ny, nz, u, v = values
                                if abs(nx*nx+ny*ny+nz*nz-1) > 0.002:
                                    raise ValueError('VVD normal is not unit length')
                                output = (y, -x, z, ny, -nx, nz, u, 1-v)
                                line = str(boneids[0]) + ' ' + ' '.join(format(v, '.17g') for v in output) + ' ' + str(nw) + ''.join(f' {boneids[k]} {weights[k]:.17g}' for k in range(nw))
                                model_text_bytes += len(line.encode('utf-8')) + 1
                                if output_bytes + model_text_bytes > 64 * 1024 * 1024:
                                    raise ValueError('output text budget exceeded')
                                lines.append(line)
            if covered != nv:
                raise ValueError('mesh coverage differs from model')
            lines += ['end', '']
            text = '\n'.join(lines)
            output_bytes += len(text.encode('utf-8'))
            if output_bytes > 64 * 1024 * 1024:
                raise ValueError('output text budget exceeded')
            files[f'body_{b}_model_{model_index}.smd'] = text
    animation_count, animation_base = md.get('<2i', 180)
    if not 0 <= animation_count <= 4096:
        raise ValueError('animation description budget exceeded')
    md.span(animation_base, animation_count, 100)
    animations = []
    section_work = 0
    for i in range(animation_count):
        at = animation_base + i * 100
        fps, flags, frames = md.get('<fii', at + 8)
        block, index = md.get('<2i', at + 52)
        section_offset, section_frames = md.get('<2i', at + 80)
        if not math.isfinite(fps) or fps <= 0 or not 1 <= frames <= 1000000 or block < 0 or index < 0 or section_frames < 0:
            raise ValueError('invalid animation description')
        sections = []
        if section_frames:
            count = frames // section_frames + 2
            section_work += count
            if section_work > 100000:
                raise ValueError('animation section budget exceeded')
            md.span(at + section_offset, count, 8)
            for s in range(count):
                sb, si = md.get('<2i', at + section_offset + s * 8)
                if sb < 0 or si < 0:
                    raise ValueError('invalid animation section')
                if sb == 0 and si:
                    md.span(at + si, 1)
                sections.append({'block': sb, 'index': si})
        elif block == 0 and index:
            md.span(at + index, 1)
        animations.append({'_offset': at, 'name': md.text(md.relative(at, at + 4)), 'fps': fps,
                           'flags': flags, 'frames': frames, 'block': block,
                           'index': index, 'sectionFrames': section_frames,
                           'sections': sections, 'decoded': False})
    files.update(_helper.recover(md, bonebase, nodes, poses, animations))
    for animation in animations:
        animation.pop('_offset', None)
        animation['poseSampleOnly'] = bool(animation['decoded'])
        if animation['decoded']:
            animation['sampledFrames'] = animation['frames']
            animation['recoveredSequenceSemantics'] = False
    include_count, include_base = md.get('<2i', 336)
    if not 0 <= include_count <= 128:
        raise ValueError('include model budget exceeded')
    md.span(include_base, include_count, 8)
    includes = [md.text(md.relative(include_base + i*8, include_base + i*8 + 4)) for i in range(include_count)]
    report = {'animationDescriptions': animations, 'includedModels': includes, 'profile': 'MDL48/model148/VTX25/27', 'geometryOnly': True, 'frontendValidation': 'Full Phoenix fixture passes bounded row-token frontend in regression; this invocation does not run frontend validation or qualify PC compilation.', 'skin': 0, 'lod': 0, 'bones': bones, 'triangles': triangle_count, 'omitted': ['Delta base-pose composition, external animations, movement/local hierarchy/zeroframe, all sequence and IK semantics, included models', 'Flex and corrective deformation', 'PHY collision', 'attachments and hitboxes', 'alternate skins and LODs', 'VMT/VTF files', 'original QC directives'], 'maximumBindMatrixRelativeError': maximum_bind_error, 'warning': 'Euler/quaternion/poseToBone consistency checked within 1e-4 relative tolerance; independent PC compiler not qualified.'}
    report['outputFiles'] = [{'name': name, 'kind': 'geometry' if name.startswith('body_') else
                              ('delta_pose_samples' if next(a for a in animations if a.get('file') == name).get('delta') else 'absolute_pose_samples')}
                             for name in files]
    files['extraction-report.json'] = json.dumps(report, indent=2) + '\n'
    if sum(len(v.encode('utf-8')) for v in files.values()) > 64 * 1024 * 1024:
        raise ValueError('output text budget exceeded')
    return files


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('mdl', type=Path)
    parser.add_argument('vvd', type=Path)
    parser.add_argument('vtx', type=Path)
    parser.add_argument('destination', type=Path)
    parser.add_argument('--validate-with', type=Path,
                        help='validate all exported geometry using this model-toolchain executable before publication')
    args = parser.parse_args()
    try:
        inputs = []
        retained = 0
        for path in (args.mdl, args.vvd, args.vtx):
            with path.open('rb') as stream:
                data = stream.read(64 * 1024 * 1024 - retained + 1)
            retained += len(data)
            if retained > 64 * 1024 * 1024:
                raise ValueError('input byte budget exceeded')
            inputs.append(data)
        files = extract(*inputs)
        if args.validate_with:
            with tempfile.TemporaryDirectory(prefix='pc-geometry-check-') as temporary:
                root = Path(temporary)
                smds = [name for name in files if name.startswith('body_') and name.endswith('.smd')]
                if not smds:
                    raise ValueError('no geometry to validate')
                for name in files:
                    if name.endswith('.smd'):
                        (root / name).write_text(files[name], encoding='utf-8')
                # A test bind sequence only; never publish as recovered animation.
                qc = '$modelname "geometry_validation.mdl"\n' + ''.join(
                    f'$body "body_{i}" "{name}"\n' for i, name in enumerate(smds))
                qc += f'$sequence "bind_validation_only" "{smds[0]}" fps 30\n'
                metadata = json.loads(files['extraction-report.json'])
                qc += ''.join(f'$sequence "raw_{i}" "{a["file"]}" fps {a["fps"]}\n' for i, a in enumerate(metadata['animationDescriptions']) if a['decoded'] and not a.get('delta'))
                (root / 'validation.qc').write_text(qc, encoding='utf-8')
                result = subprocess.run([str(args.validate_with.resolve()), 'check', str(root / 'validation.qc')], check=False)
                if result.returncode:
                    raise ValueError('exported geometry frontend validation failed')
            report = json.loads(files['extraction-report.json'])
            report['frontendValidatedThisInvocation'] = True
            report['frontendValidatedScope'] = 'geometry and absolute pose samples only; Delta samples excluded from ordinary sequence validation'
            files['extraction-report.json'] = json.dumps(report, indent=2) + '\n'
        args.destination.mkdir()
        try:
            for name, text in files.items():
                (args.destination / name).write_text(text, encoding='utf-8')
        except BaseException:
            for name in files:
                (args.destination / name).unlink(missing_ok=True)
            args.destination.rmdir()
            raise
        print(f'Geometry-only extraction written: {args.destination}')
    except (OSError, ValueError, UnicodeError, struct.error) as error:
        parser.exit(1, f'Extraction failed: {error}\n')


if __name__ == '__main__':
    main()
