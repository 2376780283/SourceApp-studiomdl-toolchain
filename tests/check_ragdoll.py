"""Independent mutations of a real PC ragdoll; no physics runtime claims."""
from pathlib import Path
import json
import struct
import subprocess
import sys
import tempfile
exe=sys.argv[1]
fixture=Path(sys.argv[2])/'example-model'
mdl=fixture/'tm_phoenix.mdl'
phy=fixture/'tm_phoenix.phy'
def run(m,p,ok):
    result=subprocess.run([exe,'experimental-check-ragdoll',str(m),str(p)],capture_output=True,text=True)
    assert (result.returncode==0)==ok,(result.stdout,result.stderr)
    if not ok: assert not result.stdout
    return result
j=json.loads(run(mdl,phy,True).stdout)
assert j['solids']==16 and j['constraints']==15 and j['bones']==125
assert j['physicsBoneMappingChecked'] and not j['engineQualified']
with tempfile.TemporaryDirectory() as tmp:
    root=Path(tmp); data=mdl.read_bytes(); table=struct.unpack_from('<I',data,160)[0]
    for label,at,value in [('range',table+172,16),('parent',table+4,0),('mapping',table+172,15)]:
        changed=bytearray(data);struct.pack_into('<I',changed,at,value)
        p=root/(label+'.mdl');p.write_bytes(changed)
        run(p,phy,False)
    for label,value in [('scaled',2.0),('singular',0.0),('reflected',-1.0)]:
        changed=bytearray(data)
        # Replace first rotation by diagonal test matrix, retaining translation.
        for r in range(3):
            for c in range(3):struct.pack_into('<f',changed,table+96+(r*4+c)*4,value if r==c==0 else float(r==c))
        p=root/(label+'.mdl');p.write_bytes(changed);run(p,phy,False)
    run(mdl,root/'missing.phy',False)
    original=phy.read_bytes()
    for label,changed in [('checksum',original[:12]+b'\0'*4+original[16:]),('truncated',original[:-100])]:
        p=root/(label+'.phy');p.write_bytes(changed);run(mdl,p,False)
    # A checksum match alone must not make an incompatible physics mapping pass.
    changed=bytearray(original);struct.pack_into('<I',changed,12,struct.unpack_from('<I',data,8)[0])
    reused=root/'reused.phy';reused.write_bytes(changed)
    wrong=bytearray(data)
    for i in range(125):struct.pack_into('<I',wrong,table+i*216+172,0)
    p=root/'all-zero-mapping.mdl';p.write_bytes(wrong);run(p,reused,False)
    # Replace one joint's parent with its child without changing file layout.
    at=16
    for _ in range(16): at+=4+struct.unpack_from('<I',original,at)[0]
    text=original[at:].decode('ascii')
    import re
    pattern=r'(ragdollconstraint\s*\{\s*"parent"\s*")[0-9]+("\s*"child"\s*")([0-9]+)'
    changed,n=re.subn(pattern,lambda m:m[1]+m[3]+m[2]+m[3],text,count=1)
    assert n==1
    # All bodies must exist before the engine constructs constraints.
    blocks=list(re.finditer(r'(\w+)\s*\{[^}]*\}',text))
    joint=next(b for b in blocks if b[1]=='ragdollconstraint')
    reordered=joint[0]+text[:joint.start()]+text[joint.end():]
    p=root/'early-joint.phy';p.write_bytes(original[:at]+reordered.encode('ascii'));run(mdl,p,False)
    solids=[b for b in blocks if b[1]=='solid'];a,b=solids[:2]
    reordered=text[:a.start()]+b[0]+text[a.end():b.start()]+a[0]+text[b.end():]
    p=root/'swapped-solids.phy';p.write_bytes(original[:at]+reordered.encode('ascii'));run(mdl,p,False)
    for key in ('mass','inertia','volume','damping'):
        damaged,numeric=re.subn(r'("'+key+r'"\s*")[^"]*',lambda m:m[1]+'-1',text,count=1)
        assert numeric==1
        p=root/('negative-'+key+'.phy');p.write_bytes(original[:at]+damaged.encode('ascii'));run(mdl,p,False)
    p=root/'self.phy';p.write_bytes(original[:at]+changed.encode('ascii'));run(mdl,p,False)
print('Phoenix ragdoll linkage and malformed resource rejection passed')
