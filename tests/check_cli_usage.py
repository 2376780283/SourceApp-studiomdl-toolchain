"""CLI help/errors must not read inputs or publish files."""
from pathlib import Path
import subprocess
import sys
import tempfile

exe = str(Path(sys.argv[1]).resolve())
commands = {'experimental-rebuild-physics-sdk2013': 6, 'experimental-export-sdk2013': 4, 'experimental-decompile-csgo': 4, 'experimental-rebuild-physics': 6, 'experimental-check-ragdoll': 2, 'experimental-export-phy-local': 2, 'experimental-compose-delta': 3, 'experimental-inspect-group': 1, 'profile': 0, 'check': 1, 'experimental-check-ani': 2,
            'experimental-export-ani': 3, 'experimental-build': 2,
            'experimental-decompile': 4}
with tempfile.TemporaryDirectory() as tmp:
    def run(*args):
        return subprocess.run([exe, *args], cwd=tmp, capture_output=True, text=True)
    for args in [('--help',), ('help',)]:
        r = run(*args)
        assert r.returncode == 0 and 'Usage:' in r.stdout and not r.stderr
    overview=run('--help').stdout
    for section in ['Core commands:', 'Experimental commands', 'Examples:', 'MDL48', 'Existing PHY can be preserved', 'Exit status:']:
        assert section in overview,section
    assert 'PHY collision geometry is not recovered' not in overview
    for command in commands:
        assert overview.split('\nOptions:')[0].count('  '+command+'\n')+overview.split('\nOptions:')[0].count('  '+command+' ') == 1,command
    for command, count in commands.items():
        canonical=run('help',command).stdout
        assert canonical==run(command,'--help').stdout
        assert '--      Treat' in canonical and 'Exit status:' in canonical
        assert ('--content-root' in canonical)==(command in ['check','experimental-build'])
        if 'sdk2013' in command:
            assert '25/27-byte records' in canonical and 'original MDL/PHY' in canonical
        if '<new-directory>' in canonical:
            assert 'parent must exist' in canonical
        for args in [('help', command), (command, '--help')]:
            r = run(*args)
            assert r.returncode == 0 and f'Usage: model-toolchain {command}' in r.stdout and not r.stderr
        for n in {max(0, count-1), count+1} - {count}:
            r = run(command, *(['missing-input']*n))
            assert r.returncode == 2 and 'expects' in r.stderr and not r.stdout
    for option in ['-game', '-MDLREPORT', '-verify', '-f', '-PrintSurfaceProps']:
        r = run(option, 'missing.qc')
        assert r.returncode == 2 and ('not implemented' in r.stderr or 'explicit dependency roots' in r.stderr) and not r.stdout
    for args, expected in [((), 'missing command'), (('-unknown',), 'unknown option'),
                           (('help', 'unknown'), 'invalid help'),
                           (('missing.dmx',), 'QC files only')]:
        r = run(*args)
        assert r.returncode == 2 and expected in r.stderr and not r.stdout
    r=run('missing.qc')
    assert r.returncode==2 and 'QC project validation failed' in r.stderr and not r.stdout
    fixture = Path(__file__).resolve().parent / 'fixtures/triangle/model.qc'
    # Previously this invocation created --help and successfully wrote a model.
    r = run('experimental-build', str(fixture), '--help')
    assert r.returncode == 0 and 'Usage:' in r.stdout and not r.stderr
    for command, count in commands.items():
        for index in range(count):
            for option, message in [('--unknown', 'unknown option'),
                                    ('-verify', 'not implemented')]:
                args = ['missing-input'] * count
                args[index] = option
                r = run(command, *args)
                assert r.returncode == 2 and message in r.stderr and not r.stdout
        r = run(command, 'missing-input', '--help')
        assert r.returncode == 0 and 'Usage:' in r.stdout and not r.stderr
    # -- ends option handling; subsequent tokens are literal positional paths.
    r = run('check', '--', '--help')
    assert r.returncode == 1 and '工程检查失败' in r.stdout and 'Usage:' not in r.stdout
    r = run('check', '--', '--unknown')
    assert r.returncode == 1 and '工程检查失败' in r.stdout
    r = run('experimental-build', '--', str(fixture), '--help')
    assert r.returncode == 0 and (Path(tmp)/'--help/model.mdl').is_file()
    import shutil
    shutil.rmtree(Path(tmp)/'--help')
    assert list(Path(tmp).iterdir()) == []
print('CLI help, arity, unsupported Source options and no-output contracts passed')
