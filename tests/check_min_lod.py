"""Source minlod/allowrootlods declaration-order contract for the experimental profile."""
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
    cases = [
        ("$allowrootlods 1\n$minlod 3", 3),
        ("$minlod 3\n$allowrootlods 1", 3),
        ("$allowrootlods 4\n$minlod 3", 4),
        ("$allowrootlods 0\n$minlod 3", 0),
        ("$allowrootlods 3\n$minlod 3", 3),
        ("$minlod 3\n$allowrootlods 4\n$allowrootlods 1", 3),
        ("$allowrootlods 1\n$minlod 0", 1),
    ]
    for index, (commands, expected) in enumerate(cases):
        qc.write_text(original+'\n'+commands+'\n')
        out = root/f'out-{index}'
        run('experimental-build', qc, out)
        assert (out/'model.mdl').read_bytes()[378] == expected
    for bad in ('-1', '256', '1.5', 'nan', 'unknown'):
        qc.write_text(original+'\n$minlod '+bad+'\n')
        out = root/'bad'
        run('experimental-build', qc, out, ok=False)
        assert not out.exists()
print('minlod and allowrootlods declaration-order contracts passed')
