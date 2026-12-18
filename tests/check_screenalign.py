"""Source screen alignment flags: target only, OR accumulation, QC recovery."""
import pathlib, shutil, struct, subprocess, sys, tempfile
exe = sys.argv[1]
def run(*args, ok=True):
    p = subprocess.run([exe, *map(str, args)], capture_output=True, text=True)
    assert (p.returncode == 0) == ok, (args, p.stdout, p.stderr)
def flags(path):
    d = path.read_bytes()
    u = lambda a: struct.unpack_from('<I', d, a)[0]
    return [u(u(160) + b * 216 + 160) for b in range(u(156))]
with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    project = root / 'project'
    shutil.copytree(pathlib.Path(__file__).parent / 'fixtures/two-bone', project)
    qc = (project / 'model.qc').read_text()
    cases = [('', [0, 0]), ('$screenalign CHILD\n', [0, 8]),
             ('$screenalign root CYLINDER\n', [16, 0]),
             ('$screenalign child sphere\n$screenalign CHILD cylinder\n$screenalign child sphere\n', [0, 24])]
    for i, (extra, expected) in enumerate(cases):
        (project / 'model.qc').write_text(qc + '\n' + extra)
        out = root / str(i)
        run('experimental-build', project / 'model.qc', out)
        actual = flags(out / 'model.mdl')
        assert [f & 24 for f in actual] == expected, actual
        for profile in ('generated', 'sdk'):
            source = out
            if profile == 'sdk':
                source = root / (str(i) + '-sdk')
                run('experimental-export-sdk2013', out / 'model.mdl', out / 'model.vvd', out / 'model.dx90.vtx', source)
                assert flags(source / 'model.mdl') == actual
            back = root / (str(i) + '-' + profile + '-back')
            run('experimental-decompile', source / 'model.mdl', source / 'model.vvd', source / 'model.dx90.vtx', back)
            text = (back / 'model.qc').read_text()
            assert text.count('$screenalign ') == sum(bool(f & bit) for f in expected for bit in (8, 16))
            if profile == 'sdk':
                mesh = next(back.glob('body_*.smd'))
                with (back / 'model.qc').open('a') as f:
                    f.write('\n$sequence bind "' + mesh.name + '" fps 1\n')
            rebuilt = root / (str(i) + '-' + profile + '-rebuilt')
            run('experimental-build', back / 'model.qc', rebuilt)
            assert flags(rebuilt / 'model.mdl') == actual
    for i, extra in enumerate(('$screenalign missing\n', '$screenalign ""\n', '$screenalign\n', '$screenalign child unknown\n', '$screenalign child\n' * 129)):
        (project / 'model.qc').write_text(qc + '\n' + extra)
        out = root / ('bad-' + str(i))
        run('experimental-build', project / 'model.qc', out, ok=False)
        assert not out.exists()
