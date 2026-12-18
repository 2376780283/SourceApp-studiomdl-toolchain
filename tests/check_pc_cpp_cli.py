"""Exercise the C++ CLI; independent test-only oracle checks raw payload values."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
from pc_raw_numeric import verify_raw

exe = str(Path(sys.argv[1]).resolve())
fixture = Path(sys.argv[2]) / 'example-model'
inputs = [fixture / ('tm_phoenix' + suffix) for suffix in ('.mdl', '.vvd', '.dx90.vtx')]
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    out = root / 'out'
    def run(args):
        return subprocess.run([exe, 'experimental-decompile', *map(str, args)], capture_output=True, text=True)
    result = run([*inputs, out])
    assert result.returncode == 0, result.stderr
    report = json.loads((out / 'extraction-report.json').read_text())
    import struct
    metadata_mdl=bytearray(inputs[0].read_bytes())
    bone_count,bone_base=struct.unpack_from('<II',metadata_mdl,156)
    expected_merge=[]
    expected_screen=[]
    for b in range(bone_count):
        owner=bone_base+b*216
        flags=struct.unpack_from('<I',metadata_mdl,owner+160)[0]
        if b==bone_count-1:
            flags|=0x40000|24
            struct.pack_into('<I',metadata_mdl,owner+160,flags)
        name_at=owner+struct.unpack_from('<i',metadata_mdl,owner)[0]
        name=metadata_mdl[name_at:metadata_mdl.index(0,name_at)].decode()
        if flags&0x40000:
            expected_merge.append('$bonemerge "'+name+'"')
        for bit,mode in ((8,'sphere'),(16,'cylinder')):
            if flags&bit:
                expected_screen.append('$screenalign "'+name+'" '+mode)
    for offset,values in ((80,(1.25,2.5,3.75)),(92,(4.5,5.25,6.75)),(104,(-7.0,-8.0,-9.0,10.0,11.0,12.0)),(128,(-1.0,-2.0,-3.0,4.0,5.0,6.0))):
        struct.pack_into('<'+str(len(values))+'f',metadata_mdl,offset,*values)
    hdr2=struct.unpack_from('<i',metadata_mdl,400)[0]
    if not hdr2:
        hdr2=len(metadata_mdl); metadata_mdl.extend(bytes(16)); struct.pack_into('<i',metadata_mdl,400,hdr2)
    struct.pack_into('<f',metadata_mdl,hdr2+12,0.5)
    struct.pack_into('<i',metadata_mdl,76,len(metadata_mdl))
    metadata_input=root/'metadata.mdl'; metadata_input.write_bytes(metadata_mdl)
    metadata_out=root/'metadata-out'
    metadata_result=run([metadata_input,inputs[1],inputs[2],metadata_out])
    assert metadata_result.returncode==0,metadata_result.stderr
    metadata_qc=(metadata_out/'model.qc').read_text()
    assert [line for line in metadata_qc.splitlines() if line.startswith('$bonemerge ')]==expected_merge
    assert [line for line in metadata_qc.splitlines() if line.startswith('$screenalign ')]==expected_screen
    for line in ('$eyeposition 2.5 -1.25 3.75','$illumposition 5.25 -4.5 6.75','$bbox -7 -8 -9 10 11 12','$cbox -1 -2 -3 4 5 6'):
        assert line in metadata_qc,(line,metadata_qc)
    import math
    recovered_deflection=float(next(line.split()[1] for line in metadata_qc.splitlines() if line.startswith('$maxeyedeflection ')))
    assert abs(recovered_deflection-math.degrees(math.acos(0.5)))<1e-5
    assert report['partial'] and report['bones'] == 125 and report['triangles'] == 41194
    smds = list(out.glob('body_*.smd'))
    assert smds
    triangles = 0
    for smd in smds:
        lines = smd.read_text().split('triangles\n', 1)[1].splitlines()
        assert lines[-1] == 'end'
        assert (len(lines)-1) % 4 == 0
        triangles += (len(lines)-1)//4
    assert triangles == 41194
    animations = report['animationDescriptions']
    assert len(animations) == 5 and all(a['decoded'] for a in animations)
    assert sum(a['frames'] for a in animations) == 305
    assert [a['delta'] for a in animations] == [False, True, False, False, False]
    assert [a['omittedIKRules'] for a in animations] == [4, 0, 4, 4, 4]
    assert [a['name'] for a in animations] == ['a_proportions_corrective_animation', 'a_proportions', '@default', '@ragdoll', '@reference']
    assert all(a['fps'] > 0 for a in animations)
    for a in animations:
        text = (out / a['file']).read_text()
        assert sum(line.startswith('time ') for line in text.splitlines()) == a['frames']
        assert not a['recoveredSequenceSemantics']
        assert a['sampledFrames'] == a['frames']
        assert a['flags'] in (0, 4) and not a['looping']
    counts = verify_raw(inputs[0].read_bytes(), animations, out)
    assert counts == (2260, 21365, 2260, 707), counts
    print('Phoenix raw rotations/positions/Quaternion64/Delta rotations:', counts)
    assert '$sequence' not in (out / 'model.qc').read_text()
    assert run([*inputs, out]).returncode != 0
    assert json.loads((out / 'extraction-report.json').read_text()) == report
    from collections import Counter
    def oriented_triangles(directory):
        triangles=Counter()
        for path in directory.glob('body_*.smd'):
            lines=path.read_text().split('triangles\n',1)[1].splitlines()[:-1]
            for i in range(0,len(lines),4):
                corners=tuple(lines[i+1:i+4])
                triangles[(lines[i],min(corners[j:]+corners[:j] for j in range(3)))]+=1
        return triangles
    reference_triangles=oriented_triangles(out)
    # SW retains global bone IDs; HW variants use palette slots. Never concatenate.
    for variant in ('dx80','sw'):
        vtx=fixture/('tm_phoenix.'+variant+'.vtx')
        if not vtx.exists(): continue
        variant_out=root/variant
        result=run([inputs[0],inputs[1],vtx,variant_out])
        assert result.returncode==0,result.stderr
        variant_report=json.loads((variant_out/'extraction-report.json').read_text())
        assert variant_report['bones']==125 and variant_report['triangles']==41194
        assert oriented_triangles(variant_out)==reference_triangles
        if variant=='sw':
            import struct
            payload=bytearray(vtx.read_bytes())
            body=struct.unpack_from('<i',payload,32)[0]
            model=body+struct.unpack_from('<i',payload,body+4)[0]
            lod=model+struct.unpack_from('<i',payload,model+4)[0]
            mesh=lod+struct.unpack_from('<i',payload,lod+4)[0]
            group=mesh+struct.unpack_from('<i',payload,mesh+4)[0]
            vertex=group+struct.unpack_from('<i',payload,group+4)[0]
            payload[vertex+6]=254
            broken_sw=root/'bad.sw.vtx';broken_sw.write_bytes(payload)
            rejected=root/'bad-sw'
            assert run([inputs[0],inputs[1],broken_sw,rejected]).returncode==1
            assert not rejected.exists()
    badout = root / 'bad'
    assert run([inputs[0], inputs[2], inputs[1], badout]).returncode != 0
    assert not badout.exists()
    # A malformed section must fail before publication; metadata-bearing
    # animations instead remain explicitly undecoded in a partial export.
    import struct
    original = inputs[0].read_bytes()
    _, animbase = struct.unpack_from('<2i', original, 180)
    broken = bytearray(original)
    struct.pack_into('<i', broken, animbase + 100 + 80, 0x7fffffff)
    malformed = root / 'malformed.mdl'
    malformed.write_bytes(broken)
    assert run([malformed, *inputs[1:], badout]).returncode != 0
    assert not badout.exists()
    truncated = root / 'truncated.mdl'
    truncated.write_bytes(inputs[0].read_bytes()[:408])
    assert run([truncated, *inputs[1:], badout]).returncode != 0
    assert not badout.exists()
print('C++ Phoenix CLI: 125 bones, 41194 triangles, exclusive output and input rejection passed')
