"""Real Phoenix geometry extraction; not full decompilation/engine qualification."""
import importlib.util
import json
from pathlib import Path
import struct
import sys
import subprocess
import tempfile

spec = importlib.util.spec_from_file_location('pc_geometry', sys.argv[1])
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)
base = Path(sys.argv[2]) / 'example-model' / 'tm_phoenix'
data = [base.with_suffix(s).read_bytes() for s in ('.mdl', '.vvd', '.dx90.vtx')]
files = module.extract(*data)
report = json.loads(files['extraction-report.json'])
assert report['bones'] == 125 and report['triangles'] == 41194 and report['geometryOnly']
assert len(report['animationDescriptions']) == 5
assert sum(bool(a['sections']) for a in report['animationDescriptions']) == 3
assert report['animationDescriptions'][1]['flags'] == 4
assert len(report['includedModels']) == 2
assert report['animationDescriptions'][0]['omittedIKRules'] == 4
assert report['animationDescriptions'][2]['omittedIKRules'] == 4
assert [a['decoded'] for a in report['animationDescriptions']] == [True, True, True, True, True]
assert report['animationDescriptions'][1]['delta']
assert report['animationDescriptions'][1]['coordinateSpace'] == 'engine local delta'
assert sum(a['sampledFrames'] for a in report['animationDescriptions']) == 305
assert sum(f['kind'] == 'delta_pose_samples' for f in report['outputFiles']) == 1
assert all(not a['recoveredSequenceSemantics'] for a in report['animationDescriptions'])
assert all(a['decodeDiagnostic'] == '' for a in report['animationDescriptions'])
for number in (1, 3, 4):
    text = files[f'animation_{number}.smd']
    assert sum(line.startswith('time ') for line in text.splitlines()) == 101
    assert 'time 100\n' in text
triangles = vertices = 0
# Independent numeric oracle: first model/mesh/group/strip's first VVD corner.
md, vd, tx = data
body = struct.unpack_from('<i', md, 236)[0]
model = body + struct.unpack_from('<i', md, body + 12)[0]
mesh = model + struct.unpack_from('<i', md, model + 76)[0]
ob = struct.unpack_from('<i', tx, 32)[0]
om = ob + struct.unpack_from('<i', tx, ob + 4)[0]
lod = om + struct.unpack_from('<i', tx, om + 4)[0]
optimized_mesh = lod + struct.unpack_from('<i', tx, lod + 4)[0]
group = optimized_mesh + struct.unpack_from('<i', tx, optimized_mesh + 4)[0]
strip = group + struct.unpack_from('<i', tx, group + 20)[0]
index_start = struct.unpack_from('<i', tx, strip + 4)[0]
index = struct.unpack_from('<H', tx, group + struct.unpack_from('<i', tx, group + 12)[0] + index_start * 2)[0]
original = struct.unpack_from('<H', tx, group + struct.unpack_from('<i', tx, group + 4)[0] + index * 9 + 4)[0]
vertex_at = struct.unpack_from('<i', vd, 56)[0] + struct.unpack_from('<i', md, model + 84)[0] + (struct.unpack_from('<i', md, mesh + 12)[0] + original) * 48
x, y, z, nx, ny, nz, u, v = struct.unpack_from('<8f', vd, vertex_at + 16)
first_lines = files['body_0_model_0.smd'].splitlines()
first_values = first_lines[first_lines.index('triangles') + 2].split()
assert tuple(map(float, first_values[1:9])) == (y, -x, z, ny, -nx, nz, u, 1-v)
count = vd[vertex_at + 15]
assert int(first_values[9]) == count
for k in range(count):
    assert int(first_values[10 + 2*k]) == vd[vertex_at + 12 + k]
    assert float(first_values[11 + 2*k]) == struct.unpack_from('<f', vd, vertex_at + 4*k)[0]
for name, text in files.items():
    if not name.startswith('body_') or not name.endswith('.smd'):
        continue
    lines = text.splitlines()
    assert lines[0] == 'version 1'
    start = lines.index('triangles') + 1
    payload = lines[start:-1]
    assert len(payload) % 4 == 0
    triangles += len(payload) // 4
    for i in range(0, len(payload), 4):
        assert payload[i] and not payload[i].startswith('"')
        for line in payload[i+1:i+4]:
            values = line.split()
            count = int(values[9])
            assert 1 <= count <= 3 and len(values) == 10 + count * 2
            assert abs(sum(float(values[11 + k*2]) for k in range(count)) - 1) < 0.0001
            vertices += 1
assert triangles == 41194 and vertices == triangles * 3
bonebase = struct.unpack_from('<i', data[0], 160)[0]
vertexbase = struct.unpack_from('<i', data[1], 56)[0]
assert report['maximumBindMatrixRelativeError'] < 0.0001
for file, offset in ((0, 236), (1, 56), (2, 32),
                     (0, bonebase + 44), (0, bonebase + 96),
                     (1, vertexbase + 28)):
    bad = list(data)
    changed = bytearray(bad[file])
    struct.pack_into('<I', changed, offset, 0x7fffffff)
    bad[file] = changed
    try:
        module.extract(*bad)
    except ValueError:
        pass
    else:
        raise AssertionError('damaged offset accepted')
if len(sys.argv) > 3:
    with tempfile.TemporaryDirectory() as temporary:
        root = Path(temporary)
        for name, text in files.items():
            (root / name).write_text(text, encoding='utf-8')
        qc = '$modelname "geometry_probe.mdl"\n' + ''.join(
            f'$body "body_{i}" "{name}"\n' for i, name in enumerate(files) if name.startswith('body_') and name.endswith('.smd'))
        # Test-only bind sequence to satisfy the current frontend contract;
        # never present this as a recovered Phoenix animation.
        first_smd = next(name for name in files if name.startswith('body_') and name.endswith('.smd'))
        qc += f'$sequence "bind_probe" "{first_smd}" fps 30\n'
        qc += ''.join(f'$sequence "raw_{i}" "{a["file"]}" fps {a["fps"]}\n' for i, a in enumerate(report['animationDescriptions']) if a['decoded'] and not a.get('delta'))
        (root / 'probe.qc').write_text(qc, encoding='utf-8')
        subprocess.run([sys.argv[3], 'check', str(root / 'probe.qc')], check=True)
        marker = root / 'marker'
        marker.write_text('preserve', encoding='utf-8')
        result = subprocess.run([sys.executable, sys.argv[1], *map(str, (base.with_suffix(s) for s in ('.mdl', '.vvd', '.dx90.vtx'))), str(root)], capture_output=True)
        assert result.returncode != 0 and marker.read_text() == 'preserve'
        published = root / 'validated'
        subprocess.run([sys.executable, sys.argv[1], *map(str, (base.with_suffix(s) for s in ('.mdl', '.vvd', '.dx90.vtx'))), str(published), '--validate-with', sys.argv[3]], check=True)
        published_report = json.loads((published / 'extraction-report.json').read_text())
        assert published_report['frontendValidatedThisInvocation']
        assert 'Delta samples excluded' in published_report['frontendValidatedScope']
        assert not (published / 'validation.qc').exists()
        rejected = root / 'rejected'
        # An unavailable validator must fail before any publication.
        result = subprocess.run([sys.executable, sys.argv[1], *map(str, (base.with_suffix(s) for s in ('.mdl', '.vvd', '.dx90.vtx'))), str(rejected), '--validate-with', str(root / 'missing-validator')], capture_output=True)
        assert result.returncode != 0 and not rejected.exists()
print(f'Phoenix: {triangles} triangles, {vertices} weighted SMD vertices')
