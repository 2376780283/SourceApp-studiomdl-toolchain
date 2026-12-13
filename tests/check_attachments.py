"""Independent Source AngleMatrix and legacy attachment binary contracts."""
import math,pathlib,shutil,struct,subprocess,sys,tempfile
exe=sys.argv[1]
def run(*args,ok=True):
 p=subprocess.run([exe,*map(str,args)],capture_output=True,text=True)
 assert (p.returncode==0)==ok,(args,p.stdout,p.stderr)
 return p

def decode(path):
 d=path.read_bytes();u=lambda a:struct.unpack_from('<I',d,a)[0]
 def text(owner,field):
  a=owner+struct.unpack_from('<i',d,field)[0];return d[a:d.index(0,a)].decode()
 result=[]
 for i in range(u(240)):
  a=u(244)+i*92;b=u(a+8);owner=u(160)+b*216
  assert d[a+60:a+92]==bytes(32)
  ancestor=b
  while ancestor!=0xffffffff:
   bone=u(160)+ancestor*216;assert u(bone+160)&0x200;ancestor=u(bone+4)
  result.append((text(a,a),text(owner,owner),u(a+4),struct.unpack_from('<12f',d,a+12)))
 return result

def compare(actual,expected,tolerance=2e-6):
 assert len(actual)==len(expected),(actual,expected)
 for a,b in zip(actual,expected):
  assert a[:3]==b[:3],(a,b)
  assert max(abs(x-y) for x,y in zip(a[3],b[3]))<tolerance,(a,b)

def matrix(pitch,yaw,roll,position):
 # Independent basis vectors: forward, -right, up (Source AngleVectors).
 p,y,r=map(math.radians,(pitch,yaw,roll));sp,cp,sy,cy,sr,cr=math.sin(p),math.cos(p),math.sin(y),math.cos(y),math.sin(r),math.cos(r)
 forward=(cp*cy,cp*sy,-sp)
 left=(sr*sp*cy-cr*sy,sr*sp*sy+cr*cy,sr*cp)
 up=(cr*sp*cy+sr*sy,cr*sp*sy-sr*cy,cr*cp)
 return tuple(v for i in range(3) for v in (forward[i],left[i],up[i],position[i]))
with tempfile.TemporaryDirectory() as tmp:
 root=pathlib.Path(tmp);p=root/'project';shutil.copytree(pathlib.Path(__file__).parent/'fixtures/two-bone',p)
 qc=(p/'model.qc').read_text()
 extra='''
$scale 2
$attachment "$muzzle" CHILD 1 2 3 rotate 23 -41 67 world_align
$scale 0.5
$attachment origin root -2 4 6
$attachment axes child 0 0 0 x_and_z_axes 2 0 0 1 0 3
$attachment ordered root 0 0 0 rotate 0 0 90 x_and_z_axes 1 0 0 0 0 1 rotate 0 90 0
$attachment "{" root 0 0 0
$attachment "}" child 0 0 0
$attachment world child 4 6 8 absolute
$attachment override root 0 0 0 absolute rotate 0 0 0
$attachment reset root 0 0 0 rotate 0 0 0 absolute
$maxeyedeflection 45
$hbox 0 root 0 0 0 1 1 1
$bodygroup visibility { blank }
'''
 (p/'model.qc').write_text(qc+extra)
 out=root/'out';run('experimental-build',p/'model.qc',out)
 expected=[('$muzzle','child',0x10000,matrix(23,-41,67,(2,4,6))),('origin','root',0,matrix(0,0,0,(-1,2,3))),('axes','child',0,matrix(0,0,0,(0,0,0))),('ordered','root',0,matrix(0,90,0,(0,0,0)))]
 expected.extend([('{','root',0,matrix(0,0,0,(0,0,0))),('}','child',0,matrix(0,0,0,(0,0,0))),
                  ('world','child',0,matrix(0,-180,0,(3,-3,4))),
                  ('override','root',0,matrix(0,-90,0,(0,0,0))),
                  ('reset','root',0,matrix(0,-180,0,(0,0,0)))])
 compare(decode(out/'model.mdl'),expected)
 for profile in ('generated','sdk'):
  source=out
  if profile=='sdk':
   source=root/'sdk';run('experimental-export-sdk2013',out/'model.mdl',out/'model.vvd',out/'model.dx90.vtx',source)
   compare(decode(source/'model.mdl'),expected)
  back=root/(profile+'-back');run('experimental-decompile',source/'model.mdl',source/'model.vvd',source/'model.dx90.vtx',back)
  if profile=='sdk':
   mesh=next(back.glob('body_*.smd'))
   with (back/'model.qc').open('a') as f:f.write('\n$sequence test_bind "'+mesh.name+'" fps 1\n')
  target=root/(profile+'-rebuilt');run('experimental-build',back/'model.qc',target)
  compare(decode(target/'model.mdl'),expected)
 # Freeze geometry at default Z90, then vary declaration-only upaxis/yaw.
 # Independently reconstruct B * local and compare with requested world axes.
 for axis,rx,ry in [('x',0,90),('-x',0,-90),('y',90,0),('-y',-90,0),('z',0,0),('-z',0,0)]:
  (p/'model.qc').write_text(qc+'\n$upaxis '+axis+'\n$origin 7 8 9 45\n$scale 2\n$attachment abs child 1 2 3 absolute\n')
  target=root/('absolute-'+axis);run('experimental-build',p/'model.qc',target)
  local=decode(target/'model.mdl')[0][3]
  # The original child bind is parent Z90 plus translation (0,1,0).
  bone=matrix(0,90,0,(-1,0,0))
  world=tuple(sum(bone[r*4+k]*local[k*4+c] for k in range(3))+(bone[r*4+3] if c==3 else 0) for r in range(3) for c in range(4))
  rotation=matrix(ry,135,rx,(0,0,0))
  expected_world=tuple((2,4,6)[r] if c==3 else rotation[c*4+r] for r in range(3) for c in range(4))
  assert max(abs(a-b) for a,b in zip(world,expected_world))<2e-6,(axis,world,expected_world)
 for i,bad in enumerate(['$attachment a root 0 0 0 rigid','$attachment a missing 0 0 0','$attachment a root 0 0 0 rotate 1 2','$attachment a root 0 0 0 x_and_z_axes 1 0 0 2 0 0','$attachment a root 0 0 0\n$attachment A child 0 0 0','$attachment a root nan 0 0','$attachment a root 0 0 0 unknown','$attachment a root 0 0 0\n'*129]):
  (p/'model.qc').write_text(qc+'\n'+bad+'\n');target=root/f'bad-{i}';run('experimental-build',p/'model.qc',target,ok=False);assert not target.exists()
 d=(out/'model.mdl').read_bytes();base=struct.unpack_from('<I',d,244)[0];bones=struct.unpack_from('<I',d,160)[0]
 for i,(at,value) in enumerate([(base,0x7fffffff),(base+4,1),(base+8,999),(base+12,0x7fc00000),(base+12,0),(base+60,1),(bones+160,0),(244,0x7fffffff)]):
  bad=bytearray(d);struct.pack_into('<I',bad,at,value);path=root/f'corrupt-{i}.mdl';path.write_bytes(bad);target=root/f'corrupt-out-{i}'
  run('experimental-decompile',path,out/'model.vvd',out/'model.dx90.vtx',target,ok=False);assert not target.exists()
 print('attachment local matrices, scale, rotation/axes order, flags, QC/SDK recovery and rejection contracts passed')
