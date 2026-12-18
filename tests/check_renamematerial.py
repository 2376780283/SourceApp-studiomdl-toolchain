import pathlib,shutil,subprocess,sys,tempfile,struct
exe=sys.argv[1]; fixture=pathlib.Path(__file__).parent/'fixtures/two-bone'
def run(*args,ok=True):
 p=subprocess.run([exe,*map(str,args)],capture_output=True,text=True)
 assert (p.returncode==0)==ok,(p.stdout,p.stderr)
 return p
with tempfile.TemporaryDirectory() as tmp:
 r=pathlib.Path(tmp);project=r/'p';shutil.copytree(fixture,project)
 qc=project/'model.qc'; original=qc.read_text(); smd=project/'reference.smd'
 smd.write_text(smd.read_text().replace('test_material','BodyMat'))
 qc.write_text(original+'\n$renamematerial bodymat NewMat\n')
 out=r/'out';run('experimental-build',qc,out)
 run('experimental-decompile',out/'model.mdl',out/'model.vvd',out/'model.dx90.vtx',r/'back')
 mdl=(out/'model.mdl').read_bytes();count,table=struct.unpack_from('<II',mdl,204)
 names=[]
 for i in range(count):
  owner=table+i*64;start=owner+struct.unpack_from('<i',mdl,owner)[0];names.append(mdl[start:mdl.index(0,start)].decode())
 assert names==['NewMat'],names
 # Geometry, skin columns and alternate-family identities must be renamed together.
 qc.write_text(original+'\n$texturegroup skins { { BodyMat } { variants/blue } }\n'
               '$renamematerial bodymat Intermediate\n$renamematerial INTERMEDIATE FinalMat\n'
               '$renamematerial variants/blue variants/green\n')
 skins=r/'skins';run('experimental-build',qc,skins)
 def decode(path):
  data=path.read_bytes();u=lambda at:struct.unpack_from('<I',data,at)[0]
  names=[]
  for i in range(u(204)):
   owner=u(208)+i*64;start=owner+struct.unpack_from('<i',data,owner)[0]
   names.append(data[start:data.index(0,start)].decode())
  refs,families,table=u(220),u(224),u(228)
  rows=[list(struct.unpack_from('<'+'H'*refs,data,table+i*refs*2)) for i in range(families)]
  return names,rows
 assert decode(skins/'model.mdl')==(['FinalMat','variants/green'],[[0,1],[1,1]])
 back=r/'skins-back';run('experimental-decompile',skins/'model.mdl',skins/'model.vvd',skins/'model.dx90.vtx',back)
 assert '$renamematerial' not in (back/'model.qc').read_text()
 mesh=next(back.glob('body_*.smd')).read_text();assert 'FinalMat' in mesh and 'BodyMat' not in mesh
 rebuilt=r/'skins-rebuilt';run('experimental-build',back/'model.qc',rebuilt)
 assert decode(rebuilt/'model.mdl')==decode(skins/'model.mdl')
 def fails(text):
  qc.write_text(original+'\n'+text+'\n');run('experimental-build',qc,r/'bad',ok=False)
 fails('$renamematerial unknown Target')
 fails('$renamematerial BodyMat NewMat\n$renamematerial BodyMat Last')
 fails('$renamematerial BodyMat NewMat\n$body late "reference.smd"')
 fails('$renamematerial BodyMat NewMat\n$texturegroup skins { { BodyMat } }')
 fails('$renamematerial BodyMat')
 fails('$renamematerial BodyMat target.vmt')
 fails('$texturegroup skins { { BodyMat } { alternate } }\n$renamematerial BodyMat alternate')
