"""Allowed root LOD header count, independent of actual LOD generation."""
import pathlib, shutil, subprocess, sys, tempfile
exe = sys.argv[1]
def run(*args, ok=True):
    p = subprocess.run([exe, *map(str, args)], capture_output=True, text=True)
    assert (p.returncode == 0) == ok, (args, p.stdout, p.stderr)
with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    project = root/'project'
    shutil.copytree(pathlib.Path(__file__).parent/'fixtures/two-bone', project)
    qc = project/'model.qc'
    original = qc.read_text()
    for count in (0, 1, 2, 255):
        qc.write_text(original+f'\n$allowrootlods 42\n$allowrootlods {count}\n')
        out = root/f'out-{count}'
        run('experimental-build', qc, out)
        data = (out/'model.mdl').read_bytes()
        assert data[376:380] == bytes((0, 0, count, 0))
        for sdk in (False, True):
            source = out
            if sdk:
                source = root/f'sdk-{count}'
                run('experimental-export-sdk2013', out/'model.mdl', out/'model.vvd', out/'model.dx90.vtx', source)
                assert (source/'model.mdl').read_bytes()[378] == count
            back = root/f'back-{count}-{sdk}'
            run('experimental-decompile', source/'model.mdl', source/'model.vvd', source/'model.dx90.vtx', back)
            text = (back/'model.qc').read_text()
            lines = [line for line in text.splitlines() if line.startswith('$allowrootlods')]
            assert lines == ([f'$allowrootlods {count}'] if count else []), lines
            if sdk:
                mesh = next(back.glob('body_*.smd'))
                with (back/'model.qc').open('a') as f: f.write(f'\n$sequence bind "{mesh.name}" fps 1\n')
            rebuilt = root/f'rebuilt-{count}-{sdk}'
            run('experimental-build', back/'model.qc', rebuilt)
            assert (rebuilt/'model.mdl').read_bytes()[378] == count
    for bad in ('', '-1', '256', '1.5', 'nan', 'inf', 'unknown'):
        qc.write_text(original+'\n$allowrootlods '+bad+'\n')
        run('experimental-build', qc, root/'bad', ok=False)
        assert not (root/'bad').exists()
    qc.write_text(original+'\n$allowrootlods 1\n$minlod 1\n')
    run('experimental-build', qc, root/'bad', ok=False)
