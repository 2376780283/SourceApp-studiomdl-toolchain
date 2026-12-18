"""Source float32 quantization and generated/SDK QC recovery oracle."""
import pathlib, shutil, struct, subprocess, sys, tempfile
exe = sys.argv[1]
def run(*args, ok=True):
    p = subprocess.run([exe, *map(str, args)], capture_output=True, text=True)
    assert (p.returncode == 0) == ok, (args, p.stdout, p.stderr)
def f32(x):
    return struct.unpack('<f', struct.pack('<f', x))[0]
def field(path):
    data = path.read_bytes()
    return struct.unpack_from('<I', data, 152)[0], data[376]
with tempfile.TemporaryDirectory() as tmp:
    root = pathlib.Path(tmp)
    project = root/'project'
    shutil.copytree(pathlib.Path(__file__).parent/'fixtures/two-bone', project)
    qc = project/'model.qc'
    original = qc.read_text()
    # Every representable byte must survive numeric QC recovery and requantization.
    for byte in range(256):
        value = byte/255
        qc.write_text(original+f'\n$constantdirectionallight {value:.17g}\n')
        out = root/'out'
        run('experimental-build', qc, out)
        assert field(out/'model.mdl') == (0x2000, byte)
        back = root/'back'
        run('experimental-decompile', out/'model.mdl', out/'model.vvd', out/'model.dx90.vtx', back)
        assert (back/'model.qc').read_text().count('$constantdirectionallight') == 1
        run('experimental-build', back/'model.qc', root/'rebuilt')
        assert field(root/'rebuilt/model.mdl') == (0x2000, byte)
        for path in (out, back, root/'rebuilt'): shutil.rmtree(path)
    for value in (0.1, 0.5, 0.99999999):
        qc.write_text(original+f'\n$constantdirectionallight 0\n$constantdirectionallight {value}\n')
        out = root/'out'
        run('experimental-build', qc, out)
        expected = int(f32(f32(value)*255))
        assert field(out/'model.mdl') == (0x2000, expected)
        sdk = root/'sdk'
        run('experimental-export-sdk2013', out/'model.mdl', out/'model.vvd', out/'model.dx90.vtx', sdk)
        assert field(sdk/'model.mdl') == (0x2000, expected)
        back = root/'sdk-back'
        run('experimental-decompile', sdk/'model.mdl', sdk/'model.vvd', sdk/'model.dx90.vtx', back)
        mesh = next(back.glob('body_*.smd'))
        with (back/'model.qc').open('a') as f: f.write(f'\n$sequence test "{mesh.name}" fps 1\n')
        run('experimental-build', back/'model.qc', root/'rebuilt')
        assert field(root/'rebuilt/model.mdl') == (0x2000, expected)
        for path in (out, sdk, back, root/'rebuilt'): shutil.rmtree(path)
    for bad in ('', '-0.01', '1.01', 'nan', 'inf', 'unknown'):
        qc.write_text(original+'\n$constantdirectionallight '+bad+'\n')
        run('experimental-build', qc, root/'bad', ok=False)
        assert not (root/'bad').exists()
