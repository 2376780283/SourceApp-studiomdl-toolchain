"""Declared SMD animation references compared with explicit sampled sequences."""
import pathlib,shutil,struct,subprocess,sys,tempfile
exe=sys.argv[1]
def run(*args,ok=True):
 p=subprocess.run([exe,*map(str,args)],capture_output=True,text=True)
 assert (p.returncode==0)==ok,(args,p.stdout,p.stderr)
 return p
with tempfile.TemporaryDirectory() as t:
 root=pathlib.Path(t);p=root/'project';shutil.copytree(pathlib.Path(__file__).parent/'fixtures/two-bone',p)
 animation=(p/'reference.smd').read_text().split('triangles')[0].rsplit('end',1)[0]+'time 1\n0 2 -3 1 0.1 0.2 0.3\n1 0 1 0 0.4 -0.2 0.1\ntime 2\n0 -1 4 2 -0.2 0.1 -0.4\n1 0 1 0 -0.1 0.3 -0.2\nend\n'
 (p/'motion.smd').write_text(animation)
 base='$modelname model.mdl\n$body body reference.smd\n'
 declarations='$animation walk motion.smd\n{\n fps 17\n loop\n}\n'
 (p/'anim.qci').write_text(declarations)
 reference=base+'$include anim.qci\n$origin 100 200 300\n$sequence first WALK\n$sequence second walk\n'
 (p/'model.qc').write_text(reference);out=root/'named';run('experimental-build',p/'model.qc',out)
 # Reference declaration state must survive subsequent origin changes.
 (p/'model.qc').write_text(base+'$sequence first motion.smd fps 17 loop\n$sequence second motion.smd {\nfps 17\nloop\n}\n')
 direct=root/'direct';run('experimental-build',p/'model.qc',direct)
 assert (out/'model.mdl').read_bytes()==(direct/'model.mdl').read_bytes()
 d=(out/'model.mdl').read_bytes();u=lambda at:struct.unpack_from('<I',d,at)[0]
 assert u(180)==u(188)==2
 for i in range(2):
  assert abs(struct.unpack_from('<f',d,u(184)+i*100+8)[0]-17)<1e-6
  assert u(u(192)+i*212+12)&1
 back=root/'back';run('experimental-decompile',out/'model.mdl',out/'model.vvd',out/'model.dx90.vtx',back)
 rebuilt=root/'rebuilt';run('experimental-build',back/'model.qc',rebuilt)
 # Independent parsed SMD comparison after a second decode (not just build success).
 second=root/'second';run('experimental-decompile',rebuilt/'model.mdl',rebuilt/'model.vvd',rebuilt/'model.dx90.vtx',second)
 def poses(path):
  text=path.read_text().split('skeleton\n',1)[1].split('end',1)[0]
  return [tuple(map(float,line.split())) for line in text.splitlines() if line.strip() and not line.startswith('time')]
 for smd in back.glob('animation_*.smd'):
  a,b=poses(smd),poses(second/smd.name);assert len(a)==len(b)
  assert max(abs(x-y) for left,right in zip(a,b) for x,y in zip(left,right))<1e-6
 # A non-loop source oracle: loop now correctly closes its final pose.
 (p/'model.qc').write_text(base+'$sequence raw motion.smd\n');raw_out=root/'raw-out';run('experimental-build',p/'model.qc',raw_out)
 raw=root/'raw';run('experimental-decompile',raw_out/'model.mdl',raw_out/'model.vvd',raw_out/'model.dx90.vtx',raw)
 # Crop by inclusive source frame numbers; compare against independently sliced SMD.
 sliced=animation.split('skeleton\n')[0]+'skeleton\n'+animation.split('time 1\n')[1].split('time 2\n')[0]
 sliced=sliced.replace('skeleton\n','skeleton\ntime 0\n')+'time 1\n'+animation.split('time 2\n')[1]
 (p/'slice.smd').write_text(sliced)
 (p/'sparse.smd').write_text(animation.replace('time 1\n','time 3\n').replace('time 2\n','time 4\n'))
 for i,option in enumerate(('frame 1 2','frames 1 999','frames -999 2','frame 2 2')):
  (p/'model.qc').write_text(base+'$animation crop motion.smd '+option+'\n$sequence first crop\n')
  target=root/f'crop-{i}';run('experimental-build',p/'model.qc',target)
  decoded=root/f'crop-decoded-{i}';run('experimental-decompile',target/'model.mdl',target/'model.vvd',target/'model.dx90.vtx',decoded)
  original=poses(raw/'animation_0.smd');expected=original if i==2 else original[2:] if i<2 else original[4:]
  actual=poses(decoded/'animation_0.smd');assert len(actual)==len(expected)
  assert max(abs(x-y) for a,b in zip(actual,expected) for x,y in zip(a,b))<0.0002,(i,actual,expected)
 (p/'model.qc').write_text(base+'$sequence first slice.smd fps 30\n');explicit=root/'explicit-crop';run('experimental-build',p/'model.qc',explicit)
 assert (root/'crop-0/model.mdl').read_bytes()==(explicit/'model.mdl').read_bytes()
 for i,bad in enumerate([
  '$sequence first walk reference.smd',
  '$sequence first walk\n$animation WALK reference.smd',
  '$animation other reference.smd {\nfps 0\n}\n$sequence first walk',
  '$animation other reference.smd {\nfps 12\n$sequence first walk',
  '$animation other reference.smd {\nunknown\n}\n$sequence first walk',
  '$sequence first walk\n$sequence FIRST walk',
  '$sequence first missing',
  '$sequence first motion.smd frame 2 1', '$sequence first motion.smd frames 4 9',
  '$sequence first motion.smd frame 0', '$sequence first motion.smd frame 0 1.5',
  '$sequence first motion.smd frame 0 2147483648',
  '$sequence first sparse.smd frames 0 4',
  '$animation unused motion.smd frames 8 9\n$sequence first walk',
 ]):
  (p/'model.qc').write_text(base+declarations+bad+'\n');target=root/f'bad-{i}';run('experimental-build',p/'model.qc',target,ok=False);assert not target.exists()
 print('named animation declaration/reference, include scope, fps/loop, frozen transform, blocks and rejection contracts passed')
