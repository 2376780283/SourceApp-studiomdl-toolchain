"""SDK2013 conversion: legacy readback, retained bytes and rejection contracts."""
import sys, subprocess, tempfile, struct
from pathlib import Path
from collections import Counter
exe=sys.argv[1]
def run(*args):
 p=subprocess.run([exe,*map(str,args)],capture_output=True,text=True)
 assert p.returncode==0,p.stderr
 return p
with tempfile.TemporaryDirectory() as tmp:
 r=Path(tmp)
 if len(sys.argv)>2:
  source=Path(sys.argv[2])
 else:
  project=r/'project';project.mkdir()
  # Asymmetric weighted triangle and changing child pose expose skinning,
  # orientation and animation regressions without external model assets.
  smd='version 1\nnodes\n0 "root" -1\n1 "child" 0\nend\nskeleton\ntime 0\n0 0 0 0 0 0 0\n1 1 2 3 0 0 0\ntime 1\n0 0 0 0 0 0 0\n1 2 3 4 0.1 0.2 0.3\nend\ntriangles\nmaterial_a\n0 0 0 0 0 0 1 0 0 2 0 0.25 1 0.75\n0 3 0 0 0 0 1 1 0 1 0 1\n1 0 2 0 0 0 1 0 1 1 1 1\nend\n'
  (project/'reference.smd').write_text(smd)
  (project/'model.qc').write_text('$modelname "sdk-test.mdl"\n$cdmaterials "test"\n$body "body" "reference.smd"\n$sequence "idle" "reference.smd" fps 24\n')
  source=r/'generated';run('experimental-build',project/'model.qc',source)
 out=r/'sdk';run('experimental-export-sdk2013',source/'model.mdl',source/'model.vvd',source/'model.dx90.vtx',out)
 original=(source/'model.mdl').read_bytes();data=(out/'model.mdl').read_bytes()
 assert struct.unpack_from('<I',data,4)[0]==48
 # Entire MDL payload (bones, materials, sequences, encoded animations, hdr2)
 # is preserved exactly; only version and checksum are allowed to change.
 a=bytearray(original);b=bytearray(data)
 for x in (a,b):x[4:12]=bytes(8)
 assert a==b
 av=bytearray((source/'model.vvd').read_bytes());bv=bytearray((out/'model.vvd').read_bytes())
 for x in (av,bv):x[8:12]=bytes(4)
 assert av==bv # includes all vertex weights, tangents, UVs and coordinates
 checks=[struct.unpack_from('<I',(out/name).read_bytes(),off)[0] for name,off in [('model.mdl',8),('model.vvd',8),('model.dx90.vtx',16)]]
 assert len(set(checks))==1
 run('experimental-decompile',out/'model.mdl',out/'model.vvd',out/'model.dx90.vtx',r/'back')
 run('experimental-decompile',source/'model.mdl',source/'model.vvd',source/'model.dx90.vtx',r/'before')
 def points(folder):
  result=Counter()
  for body,f in enumerate(sorted(folder.glob('body_*.smd'))):
   rows=f.read_text().split('triangles\n')[1].splitlines()[:-1]
   for i in range(0,len(rows),4):
    tri=[]
    for row in rows[i+1:i+4]:
     v=row.split();nw=int(v[9]);weights=tuple((int(v[10+2*w]),round(float(v[11+2*w]),7)) for w in range(nw))
     tri.append((int(v[0]),tuple(round(float(n),7) for n in v[1:9]),weights))
    # Cyclic rotations preserve winding; reversing vertex order does not.
    result[(body,rows[i],min(tuple(tri[k:]+tri[:k]) for k in range(3)))]+=1
  assert result,'empty geometry oracle'
  return result
 assert points(r/'before')==points(r/'back'),(points(r/'before'),points(r/'back'))
 def reject(vtx,label,diagnostic):
  path=r/(label+'.vtx');path.write_bytes(vtx);target=r/label
  p=subprocess.run([exe,'experimental-export-sdk2013',str(source/'model.mdl'),str(source/'model.vvd'),str(path),str(target)],capture_output=True,text=True)
  assert p.returncode==1 and diagnostic in p.stderr and not target.exists(),p.stderr
 v=bytearray((source/'model.dx90.vtx').read_bytes());table=struct.unpack_from('<I',v,24)[0]
 record=len(v);struct.pack_into('<II',v,table,1,record-table);v+=struct.pack('<Hi',0,6)+b'replacement\0'
 reject(v,'replacement','material replacement table unsupported')
 v=bytearray((source/'model.dx90.vtx').read_bytes());struct.pack_into('<I',v,table+4,123)
 reject(v,'orphan-offset','material replacement table unsupported')
 # Sparse file exceeds remaining shared budget while remaining <= per-file cap.
 huge=r/'budget.vtx'
 with huge.open('wb') as f:f.truncate(64*1024*1024)
 p=subprocess.run([exe,'experimental-export-sdk2013',str(source/'model.mdl'),str(source/'model.vvd'),str(huge),str(r/'budget')],capture_output=True,text=True)
 assert p.returncode==1 and 'SDK input budget' in p.stderr and not (r/'budget').exists(),p.stderr
 if len(sys.argv)==2:
  qc=(project/'model.qc').read_text()
  (project/'model.qc').write_text(qc.replace('$body "body" "reference.smd"','$bodygroup "body" { studio "reference.smd" blank }'))
  run('check',project/'model.qc')
  selected=r/'bodygroup';run('experimental-build',project/'model.qc',selected)
  run('experimental-export-sdk2013',selected/'model.mdl',selected/'model.vvd',selected/'model.dx90.vtx',r/'selected-sdk')
  run('experimental-decompile',selected/'model.mdl',selected/'model.vvd',selected/'model.dx90.vtx',r/'selected-back')
  assert '$bodygroup "body"' in (r/'selected-back/model.qc').read_text() and 'blank' in (r/'selected-back/model.qc').read_text()
  run('experimental-build',r/'selected-back/model.qc',r/'selected-rebuilt')
  def selection(path):
   d=path.read_bytes();u=lambda at:struct.unpack_from('<I',d,at)[0];base=u(236)
   return [(u(base+b*16+4),u(base+b*16+8)) for b in range(u(232))]
  assert selection(selected/'model.mdl')==selection(r/'selected-sdk/model.mdl')==selection(r/'selected-rebuilt/model.mdl')==[(2,1)]
  complex_qc=qc.replace('$body "body" "reference.smd"','$bodygroup "first" { blank studio "reference.smd" studio "reference.smd" }\n$bodygroup "empty" { blank }\n$bodygroup "last" { studio "reference.smd" blank }')+'$maxeyedeflection 45\n'
  (project/'model.qc').write_text(complex_qc)
  complex_group=r/'complex';run('experimental-build',project/'model.qc',complex_group)
  run('experimental-decompile',complex_group/'model.mdl',complex_group/'model.vvd',complex_group/'model.dx90.vtx',r/'complex-back')
  run('experimental-build',r/'complex-back/model.qc',r/'complex-rebuilt')
  run('experimental-export-sdk2013',complex_group/'model.mdl',complex_group/'model.vvd',complex_group/'model.dx90.vtx',r/'complex-sdk')
  assert selection(complex_group/'model.mdl')==selection(r/'complex-rebuilt/model.mdl')==selection(r/'complex-sdk/model.mdl')==[(3,1),(1,3),(2,3)]
  assert (r/'complex-back/model.qc').read_text().count('blank')==3
  run('experimental-decompile',r/'complex-sdk/model.mdl',r/'complex-sdk/model.vvd',r/'complex-sdk/model.dx90.vtx',r/'complex-sdk-back')
  assert (r/'complex-sdk-back/model.qc').read_text().count('blank')==3
  assert points(r/'complex-back')==points(r/'complex-sdk-back')
  # Exercise the PC exporter using a self-contained legacy-layout group.
  # Duplicate names cannot be authored through QC, so patch only name strings
  # after conversion; all body option and geometry records remain untouched.
  import re
  baseline=r/'complex-sdk-back'
  baseline_qc=(baseline/'model.qc').read_text()
  def option_blocks(text):
   return re.findall(r'^\$bodygroup "[^"]+"\s*(\{[^}]*\})',text,re.M)
  baseline_blocks=option_blocks(baseline_qc)
  assert len(baseline_blocks)==3
  for case,(names,expected) in enumerate((
      (('Parts','parts','PARTS_2'),('Parts','parts_2','PARTS_2_2')),
      (('Parts','Parts_2','PARTS'),('Parts','Parts_2','PARTS_3')))):
   renamed=bytearray((r/'complex-sdk/model.mdl').read_bytes())
   body_table=struct.unpack_from('<I',renamed,236)[0]
   for index,name in enumerate(names):
    owner=body_table+index*16;position=len(renamed)
    renamed.extend(name.encode()+b'\0')
    struct.pack_into('<i',renamed,owner,position-owner)
   struct.pack_into('<I',renamed,76,len(renamed))
   path=r/f'duplicate-{case}.mdl';path.write_bytes(renamed)
   target=r/f'duplicate-{case}'
   run('experimental-decompile',path,r/'complex-sdk/model.vvd',r/'complex-sdk/model.dx90.vtx',target)
   text=(target/'model.qc').read_text()
   actual=re.findall(r'^\$bodygroup "([^"]+)"',text,re.M)
   assert actual==list(expected),(actual,expected)
   assert len({name.casefold() for name in actual})==3
   assert option_blocks(text)==baseline_blocks
   for smd_path in baseline.glob('*.smd'):
    assert (target/smd_path.name).read_bytes()==smd_path.read_bytes()
   # Same input, distinct destination: naming and every exported byte are stable.
   repeat=r/f'duplicate-repeat-{case}'
   run('experimental-decompile',path,r/'complex-sdk/model.vvd',r/'complex-sdk/model.dx90.vtx',repeat)
   assert {p.name:p.read_bytes() for p in target.iterdir()}=={p.name:p.read_bytes() for p in repeat.iterdir()}
  # Decode tables independently, including signed mesh/model references and
  # exact zero-geometry records. Choose each option with engine body arithmetic.
  d=(complex_group/'model.mdl').read_bytes();v=(complex_group/'model.dx90.vtx').read_bytes()
  u=lambda data,at:struct.unpack_from('<I',data,at)[0]
  rel=lambda data,at,field:at+struct.unpack_from('<i',data,at+field)[0]
  bt=u(d,236);vb=u(v,32)
  for b,expected in enumerate([[0,3,3],[0],[3,0]]):
   bo=bt+b*16;mt=rel(d,bo,12);vo=vb+b*8;vm=rel(v,vo,4)
   assert u(d,bo+4)==u(v,vo)==len(expected)
   for i,nv in enumerate(expected):
    mo=mt+i*148;om=vm+i*8;lod=rel(v,om,4)
    assert u(d,mo+80)==nv and u(v,om)==1
    assert u(v,lod)==u(d,mo+72)==(1 if nv else 0)
    if nv:
     mesh=rel(d,mo,76);assert rel(d,mesh,4)==mo
    else:assert d[mo:mo+6]==b'blank\0'
   base=u(d,bo+8)
   for i in range(len(expected)):assert ((i*base)//base)%len(expected)==i
  corrupt=bytearray((complex_group/'model.mdl').read_bytes());body_table=struct.unpack_from('<I',corrupt,236)[0];struct.pack_into('<I',corrupt,body_table+16+8,999)
  (r/'bad-base.mdl').write_bytes(corrupt)
  p=subprocess.run([exe,'experimental-export-sdk2013',str(r/'bad-base.mdl'),str(complex_group/'model.vvd'),str(complex_group/'model.dx90.vtx'),str(r/'bad-base')],capture_output=True,text=True)
  assert p.returncode==1 and not (r/'bad-base').exists(),p.stderr
  (project/'model.qc').write_text(qc.replace('$body "body" "reference.smd"','\n'.join('$bodygroup "g%d" { studio "reference.smd" blank }'%i for i in range(31))))
  p=subprocess.run([exe,'experimental-build',str(project/'model.qc'),str(r/'overflow')],capture_output=True,text=True)
  assert p.returncode==1 and 'base overflow' in p.stderr and not (r/'overflow').exists(),p.stderr
  (project/'model.qc').write_text(qc.replace('$body "body" "reference.smd"','$bodygroup "body" { studio "reference.smd" }'))
  run('experimental-build',project/'model.qc',r/'single-studio')
  assert (r/'single-studio/model.mdl').read_bytes()==original
 print('SDK2013 legacy geometry/material/winding/weight, exact bone/animation payload and rejection contracts passed')
