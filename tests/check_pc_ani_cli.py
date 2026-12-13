"""Exercise C++ ANI export; Python supplies mutations and a numeric test oracle."""
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
from pc_ani_numeric import verify_compressed

exe = str(Path(sys.argv[1]).resolve())
root = Path(sys.argv[2]) / 'hl2-model'

def run(mdl, ani):
    return subprocess.run([exe, 'experimental-check-ani', str(mdl), str(ani)], capture_output=True, text=True)

with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    for name, blocks, refs in [('classic',16,73), ('classic_torso',3,7), ('fast',5,28), ('poison',3,14)]:
        mdl, ani = root/(name+'.mdl'), root/(name+'.ani')
        result = run(mdl, ani)
        assert result.returncode == 0, result.stderr
        assert json.loads(result.stdout) == dict(structuralOnly=True, blocks=blocks, externalReferences=refs, localReferences=0)
        m, a = mdl.read_bytes(), ani.read_bytes()
        table = struct.unpack_from('<I',m,356)[0]
        desc = struct.unpack_from('<I',m,184)[0]
        changed = tmp/'bad.mdl'
        for offset,value in [(table+12,len(a)+1),(desc+52,0xffffffff),(desc+56,0x7fffffff),(184,0x7fffffff)]:
            bad=bytearray(m);struct.pack_into('<I',bad,offset,value);changed.write_bytes(bad)
            assert run(changed,ani).returncode != 0
        # Movement/hierarchy metadata must stay inside their MDL tables.
        for count_offset,index_offset in [(desc+20,desc+24),(desc+72,desc+76)]:
            bad=bytearray(m);struct.pack_into('<I',bad,count_offset,1);struct.pack_into('<I',bad,index_offset,0x7fffffff);changed.write_bytes(bad)
            rejected=subprocess.run([exe,'experimental-export-ani',str(changed),str(ani),str(tmp/'bad-metadata')],capture_output=True,text=True)
            assert rejected.returncode != 0 and not (tmp/'bad-metadata').exists()
        # A valid appended table is accepted and remains an explicit omission.
        bad=bytearray(m);row=len(bad);bad.extend(bytes(44))
        struct.pack_into('<II',bad,desc+20,1,row-desc)
        struct.pack_into('<I',bad,76,len(bad));changed.write_bytes(bad)
        validout=tmp/(name+'-movement')
        accepted=subprocess.run([exe,'experimental-export-ani',str(changed),str(ani),str(validout)],capture_output=True,text=True)
        assert accepted.returncode==0,accepted.stderr
        omitted=json.loads((validout/'animation-report.json').read_text())['animations'][0]
        assert not omitted['decoded'] and omitted['sampledFrames']==0 and 'file' not in omitted
        assert omitted['movementCount']==1
        # Last movement float (+40) must be checked, not just a 40-byte prefix.
        bad=bytearray(m)
        row=len(bad);bad.extend(bytes(44))
        struct.pack_into('<II',bad,desc+20,1,row-desc)
        struct.pack_into('<I',bad,row+40,0x7fc00000)
        struct.pack_into('<I',bad,76,len(bad));changed.write_bytes(bad)
        rejected=subprocess.run([exe,'experimental-export-ani',str(changed),str(ani),str(tmp/'bad-metadata')],capture_output=True,text=True)
        assert rejected.returncode != 0 and not (tmp/'bad-metadata').exists()
        # Real bone flags at +160 determine the cache byte extent.
        bad=bytearray(m);bonebase=struct.unpack_from('<I',bad,160)[0]
        flags=struct.unpack_from('<I',bad,bonebase+160)[0]
        struct.pack_into('<I',bad,bonebase+160,flags|0x00200000)
        struct.pack_into('<hhI',bad,desc+88,0,1,len(bad)-desc-1)
        changed.write_bytes(bad)
        rejected=subprocess.run([exe,'experimental-export-ani',str(changed),str(ani),str(tmp/'bad-metadata')],capture_output=True,text=True)
        assert rejected.returncode != 0 and not (tmp/'bad-metadata').exists()
        # A complete hierarchy record with an invalid bone is also rejected.
        bad=bytearray(m);row=len(bad);bad.extend(bytes(48))
        struct.pack_into('<II',bad,desc+72,1,row-desc)
        struct.pack_into('<I',bad,row,0x7fffffff)
        struct.pack_into('<I',bad,76,len(bad));changed.write_bytes(bad)
        rejected=subprocess.run([exe,'experimental-export-ani',str(changed),str(ani),str(tmp/'bad-metadata')],capture_output=True,text=True)
        assert rejected.returncode != 0 and not (tmp/'bad-metadata').exists()
        # Valid bone indices do not excuse nonfinite hierarchy influence values.
        struct.pack_into('<II',bad,row,0,0xffffffff)
        struct.pack_into('<I',bad,row+20,0x7fc00000);changed.write_bytes(bad)
        rejected=subprocess.run([exe,'experimental-export-ani',str(changed),str(ani),str(tmp/'bad-metadata')],capture_output=True,text=True)
        assert rejected.returncode != 0 and not (tmp/'bad-metadata').exists()
        truncated=tmp/'bad.ani';truncated.write_bytes(a[:-1])
        assert run(mdl,truncated).returncode != 0
        assert run(ani,mdl).returncode != 0
        out=tmp/name
        exported=subprocess.run([exe,'experimental-export-ani',str(mdl),str(ani),str(out)],capture_output=True,text=True)
        assert exported.returncode==0,exported.stderr
        animations=json.loads((out/'animation-report.json').read_text())['animations']
        animbase=struct.unpack_from('<I',m,184)[0]
        for index,item in enumerate(animations):
            at=animbase+index*100
            assert item['movementCount']==struct.unpack_from('<I',m,at+20)[0]
            assert item['movementIndex']==struct.unpack_from('<I',m,at+24)[0]
            if item['movementCount']:
                movement=at+struct.unpack_from('<i',m,at+24)[0]
                assert movement>=0 and movement+item['movementCount']*44<=len(m)
            assert item['localHierarchyCount']==struct.unpack_from('<I',m,at+72)[0]
            assert item['localHierarchyIndex']==struct.unpack_from('<I',m,at+76)[0]
            if item['localHierarchyCount']:
                hierarchy=at+struct.unpack_from('<i',m,at+76)[0]
                assert hierarchy>=0 and hierarchy+item['localHierarchyCount']*48<=len(m)
            assert item['zeroframeSpan']==struct.unpack_from('<h',m,at+88)[0]
            assert item['zeroframeCount']==struct.unpack_from('<h',m,at+90)[0]
            assert item['zeroframeSpan']>=0 and item['zeroframeCount']>=0
            assert item['zeroframeIndex']==struct.unpack_from('<I',m,at+92)[0]
            if item['zeroframeCount']:
                assert item['zeroframeIndex']!=0
                assert item['zeroframeCount']==1 or item['zeroframeSpan']>0
                bonebase=struct.unpack_from('<I',m,160)[0]
                payload=0
                for bone in range(struct.unpack_from('<I',m,156)[0]):
                    flags=struct.unpack_from('<I',m,bonebase+bone*216+160)[0]
                    payload+=(6 if flags&0x00200000 else 0)*item['zeroframeCount']
                    payload+=(8 if flags&0x00400000 else 0)*item['zeroframeCount']
                zero=at+struct.unpack_from('<i',m,at+92)[0]
                assert zero>=0 and zero+payload<=len(m)
        expected={'classic':(35,774),'classic_torso':(6,345),'fast':(5,157),'poison':(9,346)}
        assert (sum(x['decoded'] for x in animations),sum(x['sampledFrames'] for x in animations))==expected[name]
        for item in animations:
            if item['decoded']:
                text=(out/item['file']).read_text()
                assert sum(s.startswith('time ') for s in text.splitlines())==item['sampledFrames']
                assert item['omittedZeroframeFallback']
            else:
                assert item['sampledFrames']==0 and 'file' not in item
        bonebase=struct.unpack_from('<I',m,160)[0]
        badout=tmp/(name+'-badout')
        for offset in [bonebase+44,bonebase+96]:
            bad=bytearray(m);struct.pack_into('<f',bad,offset,1000.0);changed.write_bytes(bad)
            rejected=subprocess.run([exe,'experimental-export-ani',str(changed),str(ani),str(badout)],capture_output=True,text=True)
            assert rejected.returncode != 0 and not badout.exists(), rejected.stdout
        # Case-only duplicate bone names are ambiguous for Source tooling.
        first_name=bonebase+struct.unpack_from('<i',m,bonebase)[0]
        second=bonebase+216
        end=m.index(b'\0',first_name)
        duplicate=m[first_name:end].swapcase()+b'\0'
        bad=bytearray(m)
        # Point the second bone at an appended case-only duplicate string.
        struct.pack_into('<I',bad,second,len(bad)-second)
        bad.extend(duplicate);struct.pack_into('<I',bad,76,len(bad));changed.write_bytes(bad)
        rejected=subprocess.run([exe,'experimental-export-ani',str(changed),str(ani),str(badout)],capture_output=True,text=True)
        assert rejected.returncode != 0 and not badout.exists()
        # Truncated ANI must also fail export before a destination is created.
        rejected=subprocess.run([exe,'experimental-export-ani',str(mdl),str(truncated),str(badout)],capture_output=True,text=True)
        assert rejected.returncode != 0 and not badout.exists()
        numeric=verify_compressed(m,a,animations,out)
        assert numeric[0] > 0 and numeric[0] == numeric[1], numeric
        print(name,'verified compressed components/external/Delta:',numeric)
        before=(out/'animation-report.json').read_bytes()
        assert subprocess.run([exe,'experimental-export-ani',str(mdl),str(ani),str(out)],capture_output=True).returncode!=0
        assert (out/'animation-report.json').read_bytes()==before
print('C++ ANI structures: four real models and malformed references passed')
