"""Source bonemerge bit and parent propagation, independent binary oracle."""
import pathlib, shutil, struct, subprocess, sys, tempfile
exe = sys.argv[1]
def run(*args, ok=True):
    p = subprocess.run([exe, *map(str, args)], capture_output=True, text=True)
    assert (p.returncode == 0) == ok, (args, p.stdout, p.stderr)
    return p

def flags(path):
    data = path.read_bytes()
    u = lambda at: struct.unpack_from('<I', data, at)[0]
    return [u(u(160) + b * 216 + 160) for b in range(u(156))]

with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    project = root / 'project'
    shutil.copytree(pathlib.Path(__file__).parent / 'fixtures/two-bone', project)
    qc = (project / 'model.qc').read_text()
    for label, declarations, expected in (
        ('none', '', [False, False]),
        ('root', '$bonemerge ROOT\n', [True, False]),
        ('child', '$bonemerge CHILD\n$bonemerge child\n', [True, True]),
    ):
        (project / 'model.qc').write_text(qc + '\n' + declarations)
        out = root / label
        run('experimental-build', project / 'model.qc', out)
        actual = flags(out / 'model.mdl')
        assert [bool(f & 0x40000) for f in actual] == expected, actual
        assert all(f & 0x400 for f in actual), actual
        for profile in ('generated', 'sdk'):
            source = out
            if profile == 'sdk':
                source = root / (label + '-sdk')
                run('experimental-export-sdk2013', out / 'model.mdl', out / 'model.vvd', out / 'model.dx90.vtx', source)
                assert flags(source / 'model.mdl') == actual
            back = root / (label + '-' + profile + '-back')
            run('experimental-decompile', source / 'model.mdl', source / 'model.vvd', source / 'model.dx90.vtx', back)
            recovered = (back / 'model.qc').read_text()
            assert recovered.count('$bonemerge ') == sum(expected), recovered
            if profile == 'sdk':
                mesh = next(back.glob('body_*.smd'))
                with (back / 'model.qc').open('a') as f:
                    f.write('\n$sequence bind "' + mesh.name + '" fps 1\n')
            rebuilt = root / (label + '-' + profile + '-rebuilt')
            run('experimental-build', back / 'model.qc', rebuilt)
            assert flags(rebuilt / 'model.mdl') == actual
    for i, declaration in enumerate(('$bonemerge missing\n', '$bonemerge ""\n', '$bonemerge\n', '$bonemerge child\n' * 129)):
        (project / 'model.qc').write_text(qc + '\n' + declaration)
        out = root / ('bad-' + str(i))
        run('experimental-build', project / 'model.qc', out, ok=False)
        assert not out.exists()
