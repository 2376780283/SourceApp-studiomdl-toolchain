"""Bounded local raw animation pose recovery, not sequence/QC recovery."""
import math
import struct


def binary32(value):
    try:
        result = struct.unpack('<f', struct.pack('<f', value))[0]
    except (OverflowError, struct.error) as error:
        raise ValueError('compressed animation binary32 overflow') from error
    if not math.isfinite(result):
        raise ValueError('nonfinite compressed animation value')
    return result


def decode_channel(md, pointer, frames):
    """Source integer-frame int16 RLE (single-result ExtractAnimValue).

    A 1/1 run covers one frame. The initial-run constant workaround in the
    separate two-result interpolation overload is not integer-frame semantics.
    """
    if not 1 <= frames <= 5000:
        raise ValueError('RLE frame budget exceeded')
    if pointer == 0:
        return [0]*frames
    values = []
    while len(values) < frames:
        valid, total = md.get('<2B', pointer)
        if not 0 < valid <= total:
            raise ValueError('invalid animation RLE run')
        samples = md.get('<'+'h'*valid, pointer+2)
        values.extend(samples[min(i, valid-1)] for i in range(min(total, frames-len(values))))
        pointer += (valid+1)*2
    return values


def recover(md, bonebase, nodes, poses, animations, _channels=None):
    # Shared only within one input invocation: channel address/count identify
    # the same immutable MDL data even through the section reader adapter.
    if _channels is None:
        _channels = {'values': {}, 'samples': 0}
    files = {}
    pose_work = 0
    text_work = 0
    for number, animation in enumerate(animations):
        animation['decoded'] = False
        for field in ('file', 'delta', 'coordinateSpace', 'scope', 'omittedIKRules'):
            animation.pop(field, None)
        animation['decodeDiagnostic'] = 'animation encoding outside supported local sampling profile'
        if animation['block']:
            animation['decodeDiagnostic'] = 'external ANI block requires dependency resolver'
        elif animation['flags'] not in (0, 4):
            animation['decodeDiagnostic'] = 'unsupported animation descriptor flags'
        delta = animation['flags'] == 4
        if animation['frames'] > 1 and animation['flags'] in (0, 4) and not animation['block']:
            at = animation['_offset']
            if any(md.integer(at + off) for off in (20, 24, 72, 76, 88, 92)):
                animation['decodeDiagnostic'] = 'movement, local hierarchy or zeroframe metadata not recovered'
                continue
            frames = animation['frames']
            sections = animation['sections']
            sf = animation.get('sectionFrames', 0) if sections else frames
            if not 1 <= frames <= 5000 or sf <= 0 or (sections and len(sections) != frames//sf+2):
                raise ValueError('invalid sectioned animation dimensions')
            pose_work += frames * len(nodes)
            if pose_work > 1000000:
                raise ValueError('animation pose budget exceeded')
            pieces = []
            piece_bytes = 0
            supported = True
            for frame in range(frames):
                last = bool(sections) and frames > sf and frame == frames-1
                section = frames // sf + 1 if last else frame // sf
                entry = sections[section] if sections else {'block': 0, 'index': animation['index']}
                channel_frame = 0 if last else frame % sf
                separate_last = bool(sections) and frames > sf
                channel_frames = 1 if last else min(sf, frames-section*sf-(1 if separate_last else 0))
                if entry['block'] or not entry['index']:
                    animation['decodeDiagnostic'] = 'external or missing local animation section'
                    supported = False
                    break
                # Sample within the section; raw values are constant while
                # compressed channels use the section-local frame index.
                class SectionReader:
                    def get(self, fmt, offset):
                        if fmt == '<i' and offset in (at+80, at+84):
                            return (0,)
                        return md.get(fmt, offset)
                    def integer(self, offset):
                        return self.get('<i', offset)[0]
                clip = dict(animation, frames=1, sections=[], index=entry['index'],
                            _channelFrame=channel_frame, _channelFrames=channel_frames)
                result = recover(SectionReader(), bonebase, nodes, poses, [clip], _channels)
                if not result:
                    animation['decodeDiagnostic'] = clip.get('decodeDiagnostic', 'unsupported section encoding')
                    supported = False
                    break
                text = result['animation_0.smd']
                prefix, body = text.split('time 0\n', 1)
                piece = 'time '+str(frame)+'\n'+body.rsplit('end\n', 1)[0]
                piece_bytes += len(piece.encode('utf-8'))
                if text_work + piece_bytes > 32*1024*1024:
                    raise ValueError('animation text budget exceeded')
                pieces.append(piece)
            if supported:
                text_work += len(prefix.encode('utf-8')) + sum(len(p.encode('utf-8')) for p in pieces) + 4
                if text_work > 32*1024*1024:
                    raise ValueError('animation text budget exceeded')
                name = f'animation_{number}.smd'
                files[name] = prefix + ''.join(pieces) + 'end\n'
                animation.update(decoded=True, file=name, decodeDiagnostic='',
                    delta=delta,
                    coordinateSpace='engine local delta' if delta else 'PC source local',
                    scope='local delta samples; no base-pose composition or QC delta semantics' if delta else 'absolute local pose samples; sequence/IK semantics not recovered',
                    omittedIKRules=md.integer(at+60))
            continue
        if animation['frames'] != 1 or animation['block'] or animation['sections'] or animation['flags'] not in (0, 4):
            continue
        if animation['index'] <= 0:
            animation['decodeDiagnostic'] = 'missing local animation record'
            continue
        # Only absolute local raw clips without movement/hierarchy/zeroframe.
        # IK rules are explicitly reported as omitted; export is a pose sample.
        at = animation['_offset']
        if any(md.integer(at + off) for off in (20, 24, 72, 76, 80, 84, 88, 92)):
            animation['decodeDiagnostic'] = 'movement, hierarchy, section or zeroframe metadata not recovered'
            continue
        ik_count = md.integer(at + 60)
        if not 0 <= ik_count <= 128:
            raise ValueError('invalid IK rule count')
        pose_work += len(nodes)
        if pose_work > 1000000:
            raise ValueError('animation pose budget exceeded')
        local = [[0.0]*6 for _ in poses] if delta else [list(p) for p in poses]
        record = at + animation['index'] if animation['index'] else 0
        seen = set()
        supported = True
        while record:
            bone, flags, next_ = md.get('<BBH', record)
            if bone == 255:
                break
            if bone >= len(nodes) or bone in seen:
                raise ValueError('invalid static animation bone chain')
            seen.add(bone)
            if bool(flags & 0x10) != delta:
                raise ValueError('animation bone delta flag differs from descriptor')
            if flags & ~0x3f or flags & 2 and flags & 0x20 or flags & 8 and flags & 0x22 or flags & 4 and flags & 1 or flags & 0x0c and flags & 0x23:
                animation['decodeDiagnostic'] = 'conflicting or unknown bone animation encoding flags'
                supported = False
                break
            end = record + 4
            if flags & 0x0c:
                sample = animation.get('_channelFrame', 0)
                count = animation.get('_channelFrames', 1)
                if not 0 <= sample < count:
                    raise ValueError('animation sample outside channel')
                for mask, pose_offset, scale_offset, bind_offset in ((8, 3, 84, 60), (4, 0, 72, 32)):
                    if not flags & mask:
                        continue
                    offsets = md.get('<3h', end)
                    values = []
                    for axis, offset in enumerate(offsets):
                        if offset < 0:
                            raise ValueError('negative animation channel offset')
                        if offset and offset < 6:
                            raise ValueError('animation channel overlaps pointer table')
                        pointer = end+offset if offset else 0
                        key = (pointer, count)
                        if key not in _channels['values']:
                            _channels['samples'] += count
                            if _channels['samples'] > 1000000:
                                raise ValueError('decoded channel sample budget exceeded')
                            _channels['values'][key] = decode_channel(md, pointer, count)
                        decoded = _channels['values'][key]
                        scale = md.get('<f', bonebase+bone*216+scale_offset+axis*4)[0]
                        base = 0 if delta else md.get('<f', bonebase+bone*216+bind_offset+axis*4)[0]
                        value = binary32(base + binary32(decoded[sample]*scale))
                        if not math.isfinite(value):
                            raise ValueError('nonfinite compressed animation value')
                        values.append(value)
                    if nodes[bone][1] == -1 and not delta:
                        if pose_offset == 0:
                            values = [values[1], -values[0], values[2]]
                        else:
                            values[2] -= math.pi/2
                    local[bone][pose_offset:pose_offset+3] = values
                    end += 6
            if flags & (2 | 0x20):
                if flags & 0x20:
                    bits = md.get('<Q', end)[0]
                    qx, qy, qz = [(((bits >> (21*k)) & 0x1fffff)-1048576)/1048576.5 for k in range(3)]
                    negative = bits >> 63
                    end += 8
                else:
                    x, y, z = md.get('<3H', end)
                    qx, qy, qz = (x-32768)/32768, (y-32768)/32768, ((z & 32767)-16384)/16384
                    negative = z >> 15
                    end += 6
                rest = 1-qx*qx-qy*qy-qz*qz
                if rest < -0.0001:
                    raise ValueError('invalid raw animation quaternion')
                qw = math.sqrt(max(0, rest)) * (-1 if negative else 1)
                norm = math.sqrt(qx*qx+qy*qy+qz*qz+qw*qw)
                qx, qy, qz, qw = (v/norm for v in (qx, qy, qz, qw))
                # At pitch +/-90 choose roll=0 and recover yaw from R01/R11.
                sinp = 2*(qw*qy-qz*qx)
                if abs(sinp) > 1-1e-10:
                    rx = 0
                    ry = math.copysign(math.pi/2, sinp)
                    rz = math.atan2(2*(qw*qz-qx*qy), 1-2*(qx*qx+qz*qz))
                else:
                    rx = math.atan2(2*(qw*qx+qy*qz), 1-2*(qx*qx+qy*qy))
                    ry = math.asin(max(-1, min(1, sinp)))
                    rz = math.atan2(2*(qw*qz+qx*qy), 1-2*(qy*qy+qz*qz))
                # Check conversion by quaternion orientation, accepting q/-q.
                sx, cx = math.sin(rx/2), math.cos(rx/2)
                sy, cy = math.sin(ry/2), math.cos(ry/2)
                sz, cz = math.sin(rz/2), math.cos(rz/2)
                reconstructed = (sx*cy*cz-cx*sy*sz, cx*sy*cz+sx*cy*sz,
                                 cx*cy*sz-sx*sy*cz, cx*cy*cz+sx*sy*sz)
                if abs(abs(sum(a*b for a, b in zip(reconstructed, (qx,qy,qz,qw))))-1) > 1e-8:
                    raise ValueError('raw quaternion Euler reconstruction differs')
                local[bone][3:] = (rx, ry, rz-math.pi/2 if nodes[bone][1] == -1 and not delta else rz)
            if flags & 1:
                position = md.get('<3e', end)
                if not all(map(math.isfinite, position)):
                    raise ValueError('nonfinite raw animation position')
                x, y, z = position
                local[bone][:3] = (y, -x, z) if nodes[bone][1] == -1 and not delta else position
                end += 6
            if next_ and next_ < end-record:
                raise ValueError('overlapping static animation records')
            record = record + next_ if next_ else 0
        if not supported:
            continue
        lines = ['version 1', 'nodes']
        lines += [f'{i} "{name}" {parent}' for i, (name, parent) in enumerate(nodes)]
        lines += ['end', 'skeleton', 'time 0']
        lines += [str(i) + ' ' + ' '.join(format(v, '.17g') for v in p) for i, p in enumerate(local)]
        lines += ['end', '']
        name = f'animation_{number}.smd'
        text = '\n'.join(lines)
        text_work += len(text.encode('utf-8'))
        if text_work > 32*1024*1024:
            raise ValueError('animation text budget exceeded')
        files[name] = text
        animation['decoded'] = True
        animation['decodeDiagnostic'] = ''
        animation['file'] = name
        animation['delta'] = delta
        animation['coordinateSpace'] = 'engine local delta' if delta else 'PC source local'
        animation['scope'] = 'local delta samples; no base-pose composition or QC delta semantics' if delta else 'absolute local pose sample; sequence/IK semantics not recovered'
        animation['omittedIKRules'] = ik_count
    return files
