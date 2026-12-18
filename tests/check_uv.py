"""Explicit normalized UV checks cover all loaded sources without changing output."""
import pathlib, shutil, subprocess, sys, tempfile
exe = sys.argv[1]
def run(*args, ok=True):
    p = subprocess.run([exe, *map(str, args)], capture_output=True, text=True)
    assert (p.returncode == 0) == ok, (args, p.stdout, p.stderr)
    return p
with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    project = root/'project'
    shutil.copytree(pathlib.Path(__file__).parent/'fixtures/two-bone', project)
    qc = project/'model.qc'; original = qc.read_text()
    smd = project/'reference.smd'; geometry = smd.read_text()
    run('experimental-build', qc, root/'baseline')
    qc.write_text(original+'\n$checkuv 0To1 0to1\n$checkuv 0to1\n')
    run('experimental-build', qc, root/'checked')
    for name in ('model.mdl', 'model.vvd', 'model.dx90.vtx'):
        assert (root/'baseline'/name).read_bytes() == (root/'checked'/name).read_bytes()
    back = root/'back'
    run('experimental-decompile', root/'checked/model.mdl', root/'checked/model.vvd', root/'checked/model.dx90.vtx', back)
    assert '$checkuv' not in (back/'model.qc').read_text()
    def uv(u, v):
        return geometry.replace('0 0 0 0 0 0 1 0 0 1 0 1', f'0 0 0 0 0 0 1 {u} {v} 1 0 1')
    for i, (u, v) in enumerate((('-0.01','0'), ('1.01','0'), ('0','-0.01'), ('0','1.01'))):
        smd.write_text(uv(u,v))
        qc.write_text(original)
        run('experimental-build', qc, root/f'unchecked-{i}')
        qc.write_text(original+'\n$checkuv 0to1\n')
        p = run('experimental-build', qc, root/'bad', ok=False)
        assert '$checkuv 0to1' in p.stdout+p.stderr
        assert not (root/'bad').exists()
    # Geometry-bearing animation sources are checked even though their triangles are not emitted.
    smd.write_text(geometry)
    (project/'bad-animation.smd').write_text(uv('2','0'))
    qc.write_text(original+'\n$animation extra "bad-animation.smd"\n$checkuv 0to1\n')
    run('experimental-build', qc, root/'bad', ok=False)
    # Source float32 conversion accepts a tiny excess which rounds to one.
    smd.write_text(uv('1.00000001','1.00000001'))
    qc.write_text(original+'\n$checkuv 0to1\n')
    run('experimental-build', qc, root/'rounded')
    smd.write_text(geometry)
    for option in ('', 'overlap', 'inverse', 'gutter 512 5', '0to1 overlap', 'unknown'):
        qc.write_text(original+'\n$checkuv '+option+'\n')
        run('experimental-build', qc, root/'bad', ok=False)
