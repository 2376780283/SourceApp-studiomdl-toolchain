"""Independent legacy hitbox records, bone usage and QC/SDK roundtrip."""
import pathlib,sys,tempfile,subprocess,shutil,struct,math
exe=sys.argv[1]
def run(*args,ok=True):
 p=subprocess.run([exe,*map(str,args)],capture_output=True,text=True)
 assert (p.returncode==0)==ok,(p.stdout,p.stderr)
 return p
with tempfile.TemporaryDirectory() as tmp:
 r=pathlib.Path(tmp);p=r/'project';shutil.copytree(pathlib.Path(__file__).parent/'fixtures/two-bone',p)
 qc=(p/'model.qc').read_text()
 # Declaration scale is independent of source load scale. Rename references
 # resolve after all commands, including when declared before renamebone.
 extra='\n$scale 2\n$hbox 3 child -10 -20 -30 40 50 60 "$chest box"\n$scale 0.5\n$hboxset "$alternate set"\n$hbox -2 root -2 -4 -6 8 10 12\n$hboxset empty\n$renamebone child renamed\n$maxeyedeflection 45\n$bodygroup visibility { blank }\n'
 (p/'model.qc').write_text(qc+extra)
 out=r/'out';run('experimental-build',p/'model.qc',out)
 def decode(path):
  d=path.read_bytes();u=lambda a:struct.unpack_from('<I',d,a)[0]
  def text(a):return d[a:d.index(0,a)].decode()
  def rel(a,f):return a+struct.unpack_from('<i',d,f)[0]
  base=u(176);sets=[]
  for i in range(u(172)):
   a=base+i*12;boxes=[]
   for j in range(u(a+4)):
    b=rel(a,a+8)+j*68;bone,group=struct.unpack_from('<ii',d,b)
    name=text(rel(b,b+32)) if u(b+32) else ''
    boxes.append((bone,group,struct.unpack_from('<6f',d,b+8),name))
    assert d[b+36:b+68]==bytes(32)
   sets.append((text(rel(a,a)),boxes))
  return sets
 expected=[('default',[(1,3,(-20.,-40.,-60.,80.,100.,120.),'$chest box')]),('$alternate set',[(0,-2,(-1.,-2.,-3.,4.,5.,6.),'')]),('empty',[])]
 assert decode(out/'model.mdl')==expected
 d=(out/'model.mdl').read_bytes();bonebase=struct.unpack_from('<I',d,160)[0]
 for b in range(2):assert struct.unpack_from('<I',d,bonebase+b*216+160)[0]&0x100
 # Hitbox corners enlarge the sequence bounds beyond the tiny mesh.
 seq=struct.unpack_from('<I',d,192)[0]
 low=struct.unpack_from('<3f',d,seq+32);high=struct.unpack_from('<3f',d,seq+44)
 assert min(low)<-30 and max(high)>100,(low,high)
 for profile in ('generated','sdk'):
  source=out
  if profile=='sdk':
   source=r/'sdk';run('experimental-export-sdk2013',out/'model.mdl',out/'model.vvd',out/'model.dx90.vtx',source)
   assert decode(source/'model.mdl')==expected
  back=r/(profile+'-back');run('experimental-decompile',source/'model.mdl',source/'model.vvd',source/'model.dx90.vtx',back)
  if profile=='sdk':
   mesh=next(back.glob('body_*.smd'))
   with (back/'model.qc').open('a') as f:f.write('\n$sequence test_bind "'+mesh.name+'" fps 1\n')
  rebuilt=r/(profile+'-rebuilt');run('experimental-build',back/'model.qc',rebuilt)
  assert decode(rebuilt/'model.mdl')==expected
 # Quantization must happen before bounds sampling: -99999999 rounds to
 # -100000000 in the output hitbox, cancelling the root translation.
 large=r/'large';shutil.copytree(pathlib.Path(__file__).parent/'fixtures/two-bone',large)
 mesh=large/'reference.smd'
 text=mesh.read_text().replace('0 0 0 0 0 0 0','0 100000000 0 0 0 0 0')
 before,tri=text.split('triangles\n');lines=tri.splitlines()
 for i in (1,2,3):
  fields=lines[i].split();fields[1]=str(float(fields[1])+1000);lines[i]=' '.join(fields)
 mesh.write_text(before+'triangles\n'+'\n'.join(lines)+'\n')
 (large/'model.qc').write_text(qc+'\n$hbox 0 root -99999999 0 0 -99999999 0 0 "rounded"\n')
 rounded=r/'rounded';run('experimental-build',large/'model.qc',rounded)
 binary=(rounded/'model.mdl').read_bytes();u=lambda a:struct.unpack_from('<I',binary,a)[0]
 seq=u(192);low=struct.unpack_from('<3f',binary,seq+32);high=struct.unpack_from('<3f',binary,seq+44)
 assert decode(rounded/'model.mdl')[0][1][0][2]==(-100000000.,0.,0.,-100000000.,0.,0.)
 # The fixture root is a static Z90 transform. Derive its Y component from
 # the serialized bind position/angle rather than the source hitbox values.
 bone=u(160);ty=struct.unpack_from('<f',binary,bone+36)[0];yaw=struct.unpack_from('<f',binary,bone+68)[0]
 actual_y=ty+math.sin(yaw)*decode(rounded/'model.mdl')[0][1][0][2][0]
 assert low[1]<=actual_y<=high[1],(low,actual_y,high)
 assert low[1]<=0<=high[1],(low,high)
 for i,bad in enumerate(['$hbox 0 missing 0 0 0 1 1 1','$hbox 0 root 0 0 0 inf 1 1', '$hboxset a\n'*33,'$hbox 0 root 0 0 0 1 1 1\n'*129]):
  (p/'model.qc').write_text(qc+'\n'+bad+'\n');target=r/f'bad-{i}';run('experimental-build',p/'model.qc',target,ok=False);assert not target.exists()
 # Signed relative offsets, bounds, bone indices, reserved fields, flags.
 base=struct.unpack_from('<I',d,176)[0];box=base+struct.unpack_from('<i',d,base+8)[0]
 for i,(at,value) in enumerate([(box,999),(box+8,0x7fc00000),(box+36,1),(base+8,0x7fffffff),(bonebase+160,0)]):
  bad=bytearray(d);struct.pack_into('<I',bad,at,value);path=r/f'corrupt-{i}.mdl';path.write_bytes(bad)
  target=r/f'corrupt-out-{i}';run('experimental-decompile',path,out/'model.vvd',out/'model.dx90.vtx',target,ok=False);assert not target.exists()
 # Source StudioMDL preserves inverted hitbox coordinates. Verify that the
 # project exporter and compiler round-trip them without normalization.
 inverted=bytearray(d)
 struct.pack_into('<f',inverted,box+8,1000.0)
 struct.pack_into('<f',inverted,box+20,-1000.0)
 inverted_path=r/'inverted.mdl';inverted_path.write_bytes(inverted)
 inverted_project=r/'inverted-project'
 run('experimental-decompile',inverted_path,out/'model.vvd',out/'model.dx90.vtx',inverted_project)
 inverted_rebuilt=r/'inverted-rebuilt'
 run('experimental-build',inverted_project/'model.qc',inverted_rebuilt)
 rebuilt=inverted_rebuilt.joinpath('model.mdl').read_bytes()
 rebuilt_base=struct.unpack_from('<I',rebuilt,176)[0]
 rebuilt_box=rebuilt_base+struct.unpack_from('<i',rebuilt,rebuilt_base+8)[0]
 assert struct.unpack_from('<6f',rebuilt,rebuilt_box+8)==(1000.,-40.,-60.,-1000.,100.,120.)
 print('legacy hitbox tables, declaration scale, rename, flags, bounds, recovery/SDK and raw inverted-bound roundtrip contracts passed')
