"""PHY preservation oracle: binary hull identity and independent named mapping."""
from pathlib import Path
import subprocess,sys,tempfile,struct,json
exe=sys.argv[1];src=Path(sys.argv[2])/'example-model'
def run(args,ok=True):
 p=subprocess.run([exe,*map(str,args)],capture_output=True,text=True)
 assert (p.returncode==0)==ok,(p.stdout,p.stderr)
 return p
with tempfile.TemporaryDirectory() as tmp:
 root=Path(tmp);out=root/'out';built=root/'built';project=root/'project'
 run(['experimental-decompile',src/'tm_phoenix.mdl',src/'tm_phoenix.vvd',src/'tm_phoenix.dx90.vtx',project])
 mesh=next(project.glob('body_*.smd')).read_text()
 (project/'bind.smd').write_text(mesh.split('triangles\n')[0])
 qcpath=project/'model.qc';qc=qcpath.read_text()
 import re
 qc=re.sub(r'\$texturegroup\s+"[^"]*"\s*\{(?:\s*\{[^{}]*\}\s*)*\}', '', qc)
 qc,n=re.subn(r'\$body\s+("[^"\\n]+"|\S+)\s+("[^"\\n]+"|\S+)',r'$bodygroup \1 { studio \2 blank }',qc)
 assert n>0,'physics fixture has no body to exercise selection'
 material=mesh.split('triangles\n')[1].splitlines()[0]
 qcpath.write_text(qc+'\n$texturegroup skins { { "'+material+'" } { "physics-test/replacement" } }\n$sequence test_bind bind.smd fps 1\n')
 run(['experimental-build',project/'model.qc',built])
 args=['experimental-rebuild-physics',src/'tm_phoenix.mdl',src/'tm_phoenix.phy',built/'model.mdl',built/'model.vvd',built/'model.dx90.vtx']
 run([*args,out]);run([*args,out],False)
 report=json.loads((out/'physics-report.json').read_text())
 def check_report(value):
  assert value['preservedExistingPayloads'] is True
  assert value['generatedConvexHulls'] is False
  assert 0<=value['maxInverseBindError']<=0.0001
  assert value['audit']['structuralOnly'] is True
  assert value['audit']['engineQualified'] is False
  assert value['audit']['physicsBoneMappingChecked'] is True
  assert value['audit']['solids']==16 and value['audit']['constraints']==15
 check_report(report)
 old=(src/'tm_phoenix.phy').read_bytes();new=(out/'model.phy').read_bytes();at=16
 for i in range(16):
  n=struct.unpack_from('<I',old,at)[0];assert old[at:at+4+n]==new[at:at+4+n];at+=4+n
 # Whitespace changes only in property serialization.
 assert re.findall(rb'"[^"]*"|[{}]|[a-z]+',old[at:].rstrip(b'\0'))==re.findall(rb'"[^"]*"|[{}]|[a-z]+',new[at:].rstrip(b'\0'))
 checks=[struct.unpack_from('<I',(out/name).read_bytes(),off)[0] for name,off in [('model.mdl',8),('model.vvd',8),('model.dx90.vtx',16),('model.phy',12)]]
 assert len(set(checks))==1
 run(['experimental-check-ragdoll',out/'model.mdl',out/'model.phy'])
 def mapping(data):
  n,t=struct.unpack_from('<II',data,156);result={}
  for i in range(n):
   a=t+i*216;s=a+struct.unpack_from('<i',data,a)[0];name=data[s:data.index(0,s)].lower();result[name]=struct.unpack_from('<I',data,a+172)[0]
  return result
 assert mapping((src/'tm_phoenix.mdl').read_bytes())==mapping((out/'model.mdl').read_bytes())
 sdk=root/'sdk2013'
 run(['experimental-rebuild-physics-sdk2013',*args[1:],sdk])
 sdkreport=json.loads((sdk/'physics-report.json').read_text())
 check_report(sdkreport)
 assert sdkreport==report,'SDK2013 conversion lost preservation evidence'
 assert struct.unpack_from('<I',(sdk/'model.mdl').read_bytes(),4)[0]==48
 checks=[struct.unpack_from('<I',(sdk/name).read_bytes(),off)[0] for name,off in [('model.mdl',8),('model.vvd',8),('model.dx90.vtx',16),('model.phy',12)]]
 assert len(set(checks))==1
 assert mapping((src/'tm_phoenix.mdl').read_bytes())==mapping((sdk/'model.mdl').read_bytes())
 assert (sdk/'model.phy').read_bytes()[16:]==new[16:]
 run(['experimental-check-ragdoll',sdk/'model.mdl',sdk/'model.phy'])
 damaged=bytearray((built/'model.mdl').read_bytes());t=struct.unpack_from('<I',damaged,160)[0];struct.pack_into('<f',damaged,t+96,123)
 bad=root/'bad.mdl';bad.write_bytes(damaged);target=root/'reject'
 run([*args[:3],bad,*args[4:],target],False);assert not target.exists()
 print('16 collision payloads preserved, properties/mapping/checksums verified, changed bind rejected')
