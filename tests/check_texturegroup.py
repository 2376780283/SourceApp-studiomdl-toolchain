"""Independent skin-table, selection, geometry retention and rejection oracle."""
import pathlib,sys,tempfile,subprocess,struct,shutil
exe=sys.argv[1]
fixtures=pathlib.Path(__file__).parent/'fixtures'
def run(*args,ok=True):
 p=subprocess.run([exe,*map(str,args)],capture_output=True,text=True)
 assert (p.returncode==0)==ok,(p.stdout,p.stderr)
 return p
with tempfile.TemporaryDirectory() as tmp:
 r=pathlib.Path(tmp);project=r/'project';shutil.copytree(fixtures/'two-bone',project)
 qc=(project/'model.qc').read_text()
 # Include a second, unaffected material so missing identity columns are visible.
 smd=project/'reference.smd';text=smd.read_text();tri=text.split('triangles\n')[1].split('end')[0]
 material=tri.splitlines()[0]
 smd.write_text(text.replace('triangles\n'+tri,'triangles\n'+tri+tri.replace(material,'unaffected',1)))
 baseline=r/'baseline';run('experimental-build',project/'model.qc',baseline)
 group='\n$texturegroup "skins" { { "%s" } { "variants/blue.vmt" } { "VARIANTS\\BLUE.VMT" } }\n'%material
 (project/'model.qc').write_text(qc+group+'$maxeyedeflection 45\n')
 out=r/'generated';run('experimental-build',project/'model.qc',out)
 def decode(path):
  d=path.read_bytes();u=lambda at:struct.unpack_from('<I',d,at)[0]
  n,t=u(204),u(208);names=[]
  for i in range(n):
   at=t+i*64;start=at+struct.unpack_from('<i',d,at)[0];names.append(d[start:d.index(0,start)].decode())
  refs,families,table=u(220),u(224),u(228)
  rows=[list(struct.unpack_from('<'+'H'*refs,d,table+f*refs*2)) for f in range(families)]
  return names,rows
 names,rows=decode(out/'model.mdl')
 assert names==[material,'unaffected','variants/blue.vmt'],names
 assert rows==[[0,1,2],[2,1,2],[2,1,2]],rows
 assert (out/'model.vvd').read_bytes()[12:]==(baseline/'model.vvd').read_bytes()[12:]
 run('experimental-decompile',out/'model.mdl',out/'model.vvd',out/'model.dx90.vtx',r/'back')
 run('experimental-build',r/'back/model.qc',r/'rebuilt')
 assert decode(r/'rebuilt/model.mdl')==(names,rows)
 run('experimental-export-sdk2013',out/'model.mdl',out/'model.vvd',out/'model.dx90.vtx',r/'sdk')
 assert decode(r/'sdk/model.mdl')==(names,rows)
 run('experimental-decompile',r/'sdk/model.mdl',r/'sdk/model.vvd',r/'sdk/model.dx90.vtx',r/'sdk-back')
 # PC recovery intentionally omits original sequence semantics. Supply an
 # explicit test sequence rather than treating local animation samples as QC.
 mesh=next((r/'sdk-back').glob('body_*.smd'))
 with (r/'sdk-back/model.qc').open('a') as f:f.write('\n$sequence test_bind "'+mesh.name+'" fps 1\n')
 run('experimental-build',r/'sdk-back/model.qc',r/'sdk-rebuilt')
 rebuilt_names,rebuilt_rows=decode(r/'sdk-rebuilt/model.mdl')
 def identity(name):return name.replace('\\','/').lower().removesuffix('.vmt')
 assert rebuilt_rows==rows and list(map(identity,rebuilt_names))==list(map(identity,names)),(rebuilt_names,rebuilt_rows)
 # Selected material names for each mesh, family and unchanged column.
 assert [[names[row[i]] for i in (0,1)] for row in rows]==[[material,'unaffected'],['variants/blue.vmt','unaffected'],['variants/blue.vmt','unaffected']]
 for i,bad in enumerate([
  '$texturegroup skins {}',
  '$texturegroup skins { {} }',
  '$texturegroup skins { { a b } { c } }',
  '$texturegroup skins { { a }',
  '$texturegroup skins { { a a.vmt } { b c } }',
  '$texturegroup skins { { a } }\n$texturegroup other { { a } }',
  '$texturegroup skins { { a } '+(' { b } '*256)+'}',
 ]):
  (project/'model.qc').write_text(qc+'\n'+bad+'\n');target=r/f'bad-{i}'
  run('experimental-build',project/'model.qc',target,ok=False);assert not target.exists()
 # A one-family declaration may add materials unused by geometry.
 (project/'model.qc').write_text(qc+'\n$texturegroup skins { { "unused/material" } }\n')
 run('experimental-build',project/'model.qc',r/'one')
 run('experimental-decompile',r/'one/model.mdl',r/'one/model.vvd',r/'one/model.dx90.vtx',r/'one-back')
 run('experimental-build',r/'one-back/model.qc',r/'one-rebuilt')
 assert decode(r/'one/model.mdl')==decode(r/'one-rebuilt/model.mdl')
 run('experimental-export-sdk2013',r/'one/model.mdl',r/'one/model.vvd',r/'one/model.dx90.vtx',r/'one-sdk')
 run('experimental-decompile',r/'one-sdk/model.mdl',r/'one-sdk/model.vvd',r/'one-sdk/model.dx90.vtx',r/'one-sdk-back')
 assert 'unused/material' in (r/'one-sdk-back/model.qc').read_text()
 # Alternate-only names need QC quoting, not raw SMD syntax. Both SDK
 # conversion and PC recovery must preserve spaces and names over 259 bytes.
 for i,alternate in enumerate(['variant with spaces','variants/'+('x'*300)]):
  (project/'model.qc').write_text(qc+'\n$texturegroup skins { { "'+material+'" } { "'+alternate+'" } }\n')
  generated=r/f'names-{i}';sdk=r/f'names-sdk-{i}';back=r/f'names-back-{i}'
  run('experimental-build',project/'model.qc',generated)
  run('experimental-export-sdk2013',generated/'model.mdl',generated/'model.vvd',generated/'model.dx90.vtx',sdk)
  assert decode(generated/'model.mdl')==decode(sdk/'model.mdl')
  run('experimental-decompile',sdk/'model.mdl',sdk/'model.vvd',sdk/'model.dx90.vtx',back)
  assert '"'+alternate+'"' in (back/'model.qc').read_text()
  mesh=next(back.glob('body_*.smd'))
  with (back/'model.qc').open('a') as f:f.write('\n$sequence test_bind "'+mesh.name+'" fps 1\n')
  rebuilt=r/f'names-rebuilt-{i}';run('experimental-build',back/'model.qc',rebuilt)
  assert decode(rebuilt/'model.mdl')==decode(generated/'model.mdl')
 # Invalid alternate index must be caught before SDK publication.
 data=bytearray((out/'model.mdl').read_bytes());table=struct.unpack_from('<I',data,228)[0]
 struct.pack_into('<H',data,table+len(names)*2,65535);(r/'bad.mdl').write_bytes(data)
 run('experimental-export-sdk2013',r/'bad.mdl',out/'model.vvd',out/'model.dx90.vtx',r/'bad-sdk',ok=False)
 assert not (r/'bad-sdk').exists()
 print('texturegroup skin mappings, unaffected columns, recovery/SDK, alias and malformed-input contracts passed')
