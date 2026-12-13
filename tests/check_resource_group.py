"""Independent fixture counts and corrupted companion boundaries."""
import json
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
exe=str(Path(sys.argv[1]).resolve())
fixtures=Path(sys.argv[2])/'hl2-model'
def inspect(path):
    r=subprocess.run([exe,'experimental-inspect-group',str(path)],capture_output=True,text=True)
    assert r.returncode==0,r.stderr
    return {f['role']:f for f in json.loads(r.stdout)['files']}
for name,solids,lods in [('classic',16,7),('classic_legs',7,7),('classic_torso',8,7),('fast',15,6),('poison',15,6)]:
    files=inspect(fixtures/(name+'.mdl'))
    assert files['.vvd']['status']=='inspected' and files['.vvd']['lods']==lods
    assert len(files['.vvd']['lodVertexCounts'])==lods
    assert files['.phy']['solids']==solids
    assert files['.phy']['vphyTaggedSolids']==solids
    assert not files['.phy']['constraintsDecoded']
    assert files['.phy']['constraintRecordsChecked'] and files['.phy']['solidPropertyCount']==solids
    assert files['.phy']['constraintCount']==solids-1
    expected_triangles={'classic':384,'classic_legs':132,'classic_torso':170,'fast':384,'poison':572}
    assert files['.phy']['boundedHullCount']==solids
    assert files['.phy']['boundedTriangleCount']==expected_triangles[name]
    for suffix in ['.sw.vtx','.dx80.vtx','.dx90.vtx']:
        if name=='fast' and suffix=='.dx90.vtx':
            assert files[suffix]['status']=='invalid'
        else:
            assert files[suffix]['status']=='inspected' and files[suffix]['lods']==lods
            assert not files[suffix]['geometryQualified']
            assert files[suffix]['mdlMeshLodIndicesChecked']==(name != 'classic_legs')
    exported=subprocess.run([exe,'experimental-export-phy-local',str(fixtures/(name+'.mdl')),str(fixtures/(name+'.phy'))],capture_output=True,text=True)
    assert exported.returncode==0,exported.stderr
    lines=exported.stdout.splitlines()
    vertices=[tuple(map(float,line.split()[1:])) for line in lines if line.startswith('v ')]
    faces=[tuple(map(int,line.split()[1:])) for line in lines if line.startswith('f ')]
    assert len(faces)==expected_triangles[name] and len(vertices)==len(faces)*3
    assert sum(line.startswith('g ') for line in lines)==solids
    # Independent binary walk: compare serialized point triples directly to OBJ.
    binary=(fixtures/(name+'.phy')).read_bytes();at=16;expected=[]
    for solid in range(solids):
        size=struct.unpack_from('<I',binary,at)[0];at+=4;surface=at+28
        nodes=[surface+struct.unpack_from('<i',binary,surface+32)[0]];seen=set()
        while nodes:
            node=nodes.pop();right,offset=struct.unpack_from('<ii',binary,node)
            if right:
                nodes.extend([node+28,node+right]);continue
            ledge=node+offset
            if ledge in seen:continue
            seen.add(ledge)
            points=ledge+struct.unpack_from('<i',binary,ledge)[0]
            triangles=struct.unpack_from('<h',binary,ledge+12)[0]
            for triangle in range(triangles):
                for edge in range(3):
                    index=struct.unpack_from('<H',binary,ledge+16+triangle*16+4+edge*4)[0]
                    expected.append(struct.unpack_from('<3f',binary,points+index*16))
        at+=size
    assert len(vertices)==len(expected)
    for actual,want in zip(vertices,expected):
        assert all(abs(a-b)<=max(1e-12,abs(b)*1e-8) for a,b in zip(actual,want))
    assert faces==[(i+1,i+2,i+3) for i in range(0,len(vertices),3)]
with tempfile.TemporaryDirectory() as tmp:
    p=Path(tmp)/'sample.mdl';shutil.copyfile(fixtures/'classic.mdl',p)
    assert all(f['status']=='missing' for f in inspect(p).values())
    for suffix,offset,value in [('.vvd',56,0x7fffffff),('.vvd',48,0x7fffffff),('.sw.vtx',24,0x7fffffff),('.sw.vtx',32,0x7fffffff),('.dx80.vtx',16,0),('.phy',16,0x7fffffff),('.phy',8,0xffffffff),('.phy',24,0x7fffffff)]:
        target=p.with_suffix(suffix)
        payload=bytearray((fixtures/('classic'+suffix)).read_bytes())
        struct.pack_into('<I',payload,offset,value);target.write_bytes(payload)
        assert inspect(p)[suffix]['status']=='invalid'
        target.unlink()
    target=p.with_suffix('.sw.vtx')
    payload=bytearray((fixtures/'classic.sw.vtx').read_bytes())
    # Traverse the first body/model/LOD/mesh/group to mutate origMeshVertID.
    body=struct.unpack_from('<I',payload,32)[0]
    model=body+struct.unpack_from('<i',payload,body+4)[0]
    lod=model+struct.unpack_from('<i',payload,model+4)[0]
    mesh=lod+struct.unpack_from('<i',payload,lod+4)[0]
    group=mesh+struct.unpack_from('<i',payload,mesh+4)[0]
    vertex=group+struct.unpack_from('<i',payload,group+4)[0]
    struct.pack_into('<H',payload,vertex+4,65535)
    target.write_bytes(payload)
    assert inspect(p)['.sw.vtx']['status']=='invalid'
    target.unlink()
    target=p.with_suffix('.phy')
    payload=(fixtures/'classic.phy').read_bytes()
    # First solid starts at 20; VPHY header is 28 bytes; root is surface-relative.
    surface=48
    root=surface+struct.unpack_from('<i',payload,surface+32)[0]
    ledge=root+struct.unpack_from('<i',payload,root+4)[0]
    for offset,value in [(surface+32,0x7fffffff),(root,0),(ledge,0x7fffffff),
                         (ledge+20,0x7fffffff)]:
        bad=bytearray(payload)
        struct.pack_into('<I',bad,offset,value)
        if offset==root: # self-pointing internal node must fail bounded traversal
            struct.pack_into('<I',bad,offset,4)
        target.write_bytes(bad)
        assert inspect(p)['.phy']['status']=='invalid'
        rejected=subprocess.run([exe,'experimental-export-phy-local',str(p),str(target)],capture_output=True,text=True)
        assert rejected.returncode==1 and not rejected.stdout
    for old,new in [(b'"xmin" "-44.000000"',b'"xmin" "9999999999"'),
                    (b'"child" "1"',b'"child" "0"'),
                    (b'"mass" "25.139332"',b'"mass" "-5.139332"')]:
        assert old in payload
        target.write_bytes(payload.replace(old,new,1))
        assert inspect(p)['.phy']['status']=='invalid'
    target.unlink()
    target=p.with_suffix('.vtx');shutil.copyfile(fixtures/'classic.sw.vtx',target)
    assert inspect(p)['.vtx']['status']=='inspected' # structural only; no variant inference
    base=Path(tmp)/'base.smd';delta=Path(tmp)/'delta.smd'
    header='version 1\nnodes\n0 "root" -1\nend\nskeleton\ntime 0\n'
    base.write_text(header+'0 1 2 3 0 0 0\nend\n')
    delta.write_text(header+'0 4 5 6 0 0 0\nend\n')
    r=subprocess.run([exe,'experimental-compose-delta','post',str(base),str(delta)],capture_output=True,text=True)
    assert r.returncode==0 and '0 5 7 9 0 0 0' in r.stdout,r.stderr
    delta.write_text(header+'0 4 5 6 0 0 0\n')
    r=subprocess.run([exe,'experimental-compose-delta','post',str(base),str(delta)],capture_output=True,text=True)
    assert r.returncode==1 and not r.stdout
print('Five groups, 14 valid VTX variants, 61 PHY solids; missing/corrupt companions and explicit Delta CLI passed')
