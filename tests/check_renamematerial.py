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
 def fails(text):
  qc.write_text(original+'\n'+text+'\n');run('experimental-build',qc,r/'bad',ok=False)
 fails('$renamematerial unknown Target')
 fails('$renamematerial BodyMat NewMat\n$renamematerial BodyMat Last')
 fails('$renamematerial BodyMat NewMat\n$body late "reference.smd"')
 fails('$renamematerial BodyMat NewMat\n$texturegroup skins { { BodyMat } }')
 fails('$renamematerial BodyMat')
