"""Independent explicit CSGO33/35 oracle; requires supplied model companions."""
from pathlib import Path
import sys,struct,subprocess,tempfile,json,re,shlex,math
exe,source=sys.argv[1:3];base=Path(source);md=base.with_suffix('.mdl').read_bytes();vd=base.with_suffix('.vvd').read_bytes();tx=base.with_suffix('.dx90.vtx').read_bytes()
def u(data,at):return struct.unpack_from('<I',data,at)[0]
def h(data,at):return struct.unpack_from('<H',data,at)[0]
def rel(data,at,field):return at+u(data,at+field)
with tempfile.TemporaryDirectory() as temp:
 out=Path(temp)/'project'
 args=[exe,'experimental-decompile-csgo',str(base.with_suffix('.mdl')),str(base.with_suffix('.vvd')),str(base.with_suffix('.dx90.vtx')),str(out)]
 p=subprocess.run(args,capture_output=True,text=True);assert p.returncode==0,p.stderr
 qc=(out/'model.qc').read_text();groups=re.findall(r'\$bodygroup "([^"]*)"\s*\{([^}]*)\}',qc)
 assert len(groups)==u(md,232)
 def string(at):return md[at:md.index(0,at)].decode()
 for b,(name,content) in enumerate(groups):
  at=u(md,236)+b*16;assert name==string(rel(md,at,0))
  entries=re.findall(r'studio "([^"]*)"|\b(blank)\b',content);assert len(entries)==u(md,at+4)
  for m,(filename,blank) in enumerate(entries):
   nv=u(md,rel(md,at,12)+m*148+80);assert bool(blank)==(nv==0)
 for i in range(u(md,212)):
  directory=string(u(md,u(md,216)+i*4)).replace('\\','/')
  assert '$cdmaterials "'+directory+'"' in qc
 attachments=[shlex.split(line) for line in qc.splitlines() if line.startswith('$attachment ')]
 assert len(attachments)==u(md,240)
 for i,tokens in enumerate(attachments):
  at=u(md,244)+i*92;bone=u(md,160)+u(md,at+8)*216
  assert tokens[1]==string(rel(md,at,0)) and tokens[2]==string(rel(md,bone,0))
  matrix=struct.unpack_from('<12f',md,at+12)
  assert max(abs(float(tokens[3+r])-matrix[r*4+3]) for r in range(3))<1e-7
  assert tokens[6]=='x_and_z_axes'
  assert max(abs(float(tokens[7+c*3+r])-matrix[r*4+column]) for c,column in enumerate((0,2)) for r in range(3))<1e-7
  assert ('world_align' in tokens)==bool(u(md,at+4)&0x10000)
 total=0
 for b in range(u(md,232)):
  body=u(md,236)+b*16;ob=u(tx,32)+b*8
  for m in range(u(md,body+4)):
   model=rel(md,body,12)+m*148;om=rel(tx,ob,4)+m*8;lod=rel(tx,om,4)
   if not u(md,model+80):
    assert not (out/f'body_{b}_model_{m}.smd').exists();continue
   lines=(out/f'body_{b}_model_{m}.smd').read_text().split('triangles\n')[1].splitlines()[:-1];cursor=0
   for mesh in range(u(md,model+72)):
    mm=rel(md,model,76)+mesh*116;tm=rel(tx,lod,4)+mesh*9
    for g in range(u(tx,tm)):
     group=rel(tx,tm,4)+g*33;indices=rel(tx,group,12);vertices=rel(tx,group,4)
     for s in range(u(tx,group+16)):
      strip=rel(tx,group,20)+s*35;assert tx[strip+18]==1
      n,start=struct.unpack_from('<II',tx,strip)
      for k in range(0,n,3):
       cursor+=1;total+=1
       for j in range(3):
        idx=h(tx,indices+(start+k+j)*2);original=h(tx,vertices+idx*9+4)
        v=u(vd,56)+u(md,model+84)+(u(md,mm+12)+original)*48
        weights=struct.unpack_from('<3f',vd,v);x,y,z,nx,ny,nz,a,c=struct.unpack_from('<8f',vd,v+16);nw=vd[v+15]
        expected=[vd[v+12],y,-x,z,ny,-nx,nz,a,1-c,nw]
        for w in range(nw):expected += [vd[v+12+w],weights[w]]
        actual=list(map(float,lines[cursor].split()));cursor+=1
        assert len(actual)==len(expected) and max(abs(a-b) for a,b in zip(actual,expected))<1e-7
   assert cursor==len(lines)
 assert total==json.loads((out/'extraction-report.json').read_text())['triangles']
 bad=Path(temp)/'bad.vtx';data=bytearray(tx);body=u(tx,32);model=rel(tx,body,4);lod=rel(tx,model,4);mesh=rel(tx,lod,4);group=rel(tx,mesh,4);strip=rel(tx,group,20);struct.pack_into('<I',data,strip,0x7fffffff);bad.write_bytes(data)
 args[-2]=str(bad);args[-1]=str(Path(temp)/'reject');p=subprocess.run(args,capture_output=True,text=True);assert p.returncode!=0 and not Path(args[-1]).exists()
 # Invalid body encoding must fail before output publication.
 badmdl=Path(temp)/'bad.mdl';data=bytearray(md);struct.pack_into('<I',data,u(md,236)+8,7);badmdl.write_bytes(data)
 args[2]=str(badmdl);args[4]=str(base.with_suffix('.dx90.vtx'));args[5]=str(Path(temp)/'reject-body')
 p=subprocess.run(args,capture_output=True,text=True);assert p.returncode!=0 and not Path(args[5]).exists()
 # Synthetic metadata mutations exercise failures before geometry publication.
 def reject_metadata(label,names,refs,families,indices):
  data=bytearray(md);texturebase=len(data);data.extend(bytes(64*len(names)))
  for i,name in enumerate(names):
   owner=texturebase+i*64;struct.pack_into('<i',data,owner,len(data)-owner);data.extend(name.encode()+b'\0')
  skin=len(data);data.extend(struct.pack('<'+'H'*len(indices),*indices))
  for at,value in [(204,len(names)),(208,texturebase),(220,refs),(224,families),(228,skin),(76,len(data))]:struct.pack_into('<I',data,at,value)
  path=Path(temp)/(label+'.mdl');path.write_bytes(data)
  command=[exe,'experimental-decompile-csgo',str(path),str(base.with_suffix('.vvd')),str(base.with_suffix('.dx90.vtx')),str(Path(temp)/label)]
  result=subprocess.run(command,capture_output=True,text=True)
  assert result.returncode!=0 and not Path(command[-1]).exists(),result.stdout
  return result.stderr
 assert 'skin material reference invalid' in reject_metadata('single-skin-invalid',['body'],2,1,[0,1])
 assert 'alias ambiguously' in reject_metadata('alias',['Body','body.vmt','other'],2,2,[0,1,0,2])
 assert 'QC output budget exceeded' in reject_metadata('budget',['x'*259],1000,1000,[0]*1000000)
 print(f'{total} triangles independently checked: positions normals UV weights; bodygroups/blank/material directories/attachment matrices checked; malformed strip/body base rejected')
