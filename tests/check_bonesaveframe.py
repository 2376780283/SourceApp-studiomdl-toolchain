"""Explicit Source saveframe bone-use flags, generated and PC QC recovery."""
import pathlib, shutil, struct, subprocess, sys, tempfile
exe=sys.argv[1]
def run(*args,ok=True):
 p=subprocess.run([exe,*map(str,args)],capture_output=True,text=True)
 assert (p.returncode==0)==ok,(args,p.stdout,p.stderr)
 return p
def flags(path):
 d=path.read_bytes();u=lambda at:struct.unpack_from('<I',d,at)[0]
 return [u(u(160)+216*i+160) for i in range(u(156))]
with tempfile.TemporaryDirectory() as tmp:
 r=pathlib.Path(tmp);project=r/'project';shutil.copytree(pathlib.Path(__file__).parent/'fixtures/two-bone',project)
 qc=project/'model.qc';original=qc.read_text()
 cases=[('',[0,0]),('$bonesaveframe root position',[0x200000,0]),('$bonesaveframe child rotation',[0,0x400000]),('$bonesaveframe ROOT position rotation\n$bonesaveframe root rotation',[0x600000,0])]
 for i,(declaration,expected) in enumerate(cases):
  qc.write_text(original+'\n'+declaration+'\n');out=r/f'out-{i}';run('experimental-build',qc,out)
  actual=flags(out/'model.mdl');assert [f&0x600000 for f in actual]==expected,actual
  back=r/f'back-{i}';run('experimental-decompile',out/'model.mdl',out/'model.vvd',out/'model.dx90.vtx',back)
  text=(back/'model.qc').read_text();count=sum(bool(f&0x600000) for f in expected)
  assert text.count('$bonesaveframe ')==sum((bool(f&0x200000)+bool(f&0x400000)) for f in expected),text
  assert '$bonesaveframe "root" position' in text if expected[0]&0x200000 else '$bonesaveframe "root" position' not in text
  assert '$bonesaveframe "root" rotation' in text if expected[0]&0x400000 else '$bonesaveframe "root" rotation' not in text
  mesh=next(back.glob('body_*.smd'))
  with (back/'model.qc').open('a') as f:f.write(f'\n$sequence bind "{mesh.name}" fps 1\n')
  rebuilt=r/f'rebuilt-{i}';run('experimental-build',back/'model.qc',rebuilt)
  assert [f&0x600000 for f in flags(rebuilt/'model.mdl')]==expected
 for bad in ('$bonesaveframe root','$bonesaveframe missing position','$bonesaveframe root scale'):
  qc.write_text(original+'\n'+bad+'\n');run('experimental-build',qc,r/'bad',ok=False)
