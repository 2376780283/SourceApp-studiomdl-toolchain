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
    sequence_count,sequence_table=struct.unpack_from('<II',metadata_mdl,188)
    sequence_bone_count=struct.unpack_from('<I',metadata_mdl,156)[0]
    expected_sequences=[]
    for index in range(sequence_count):
        owner=sequence_table+index*212
        label=owner+struct.unpack_from('<i',metadata_mdl,owner+4)[0]
        name=metadata_mdl[label:metadata_mdl.index(0,label)].decode()
        activity_offset=struct.unpack_from('<i',metadata_mdl,owner+8)[0]
        activity_start=owner+activity_offset
        activity=metadata_mdl[activity_start:metadata_mdl.index(0,activity_start)].decode() if activity_offset else ''
        width,height=struct.unpack_from('<II',metadata_mdl,owner+68)
        indices=owner+struct.unpack_from('<i',metadata_mdl,owner+60)[0]
        animation_indices=list(struct.unpack_from('<'+str(width*height)+'h',metadata_mdl,indices))
        weight_table=owner+struct.unpack_from('<i',metadata_mdl,owner+156)[0]
        weights=list(struct.unpack_from('<'+str(sequence_bone_count)+'f',metadata_mdl,weight_table))
        event_count=struct.unpack_from('<I',metadata_mdl,owner+24)[0]
        event_table=owner+struct.unpack_from('<i',metadata_mdl,owner+28)[0]
        event_records=[]
        for event in range(event_count):
            record=event_table+event*80
            cycle,event_id,event_type=struct.unpack_from('<fii',metadata_mdl,record)
            options=metadata_mdl[record+12:record+76].split(b'\0',1)[0].decode()
            offset=struct.unpack_from('<i',metadata_mdl,record+76)[0]
            start=record+offset
            event_name=metadata_mdl[start:metadata_mdl.index(0,start)].decode() if offset else ''
            event_records.append({'cycle':cycle,'event':event_id,'type':event_type,'options':options,'name':event_name})
        layer_count,layer_offset=struct.unpack_from('<ii',metadata_mdl,owner+148)
        layer_records=[]
        for layer in range(layer_count):
            values=struct.unpack_from('<hhIffff',metadata_mdl,owner+layer_offset+layer*24)
            layer_records.append(dict(zip(('sequence','pose','flags','start','peak','tail','end'),values)))
        expected_sequences.append({'index':index,'name':name,
            'flags':struct.unpack_from('<I',metadata_mdl,owner+12)[0],
            'activityName':activity,
            'declaredEventCount':event_count,'events':event_records,'autolayers':layer_records,
            'declaredBlendCount':struct.unpack_from('<I',metadata_mdl,owner+56)[0],
            'blendGrid':[width,height],'localAnimationIndices':animation_indices,
            'boneWeights':weights,'semanticsRecovered':False})
    assert expected_sequences
    for actual,expected in zip(report['localSequences'],expected_sequences):
        # JSON decimals must round back to the exact original binary32 weights.
        assert struct.pack('<'+str(sequence_bone_count)+'f',*actual['boneWeights'])==struct.pack('<'+str(sequence_bone_count)+'f',*expected['boneWeights'])
        expected['boneWeights']=actual['boneWeights']
    assert report['localSequences']==expected_sequences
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
    # Source mstudiomodelgroup_t: both strings are relative to the row.
    include_table=len(metadata_mdl)
    metadata_mdl.extend(bytes(16))
    expected_includes=[]
    for index,(label,path) in enumerate((('shared','models/shared.mdl'),('legacy',r'models\legacy.mdl'))):
        owner=include_table+index*8
        for field,text in ((0,label),(4,path)):
            position=len(metadata_mdl)
            metadata_mdl.extend(text.encode()+b'\0')
            struct.pack_into('<i',metadata_mdl,owner+field,position-owner)
        expected_includes.append({'label':label,'path':path,'resolved':False})
    struct.pack_into('<ii',metadata_mdl,336,2,include_table)
    # Synthetic Source event exercises signed IDs and JSON escaping without QC.
    event_table=len(metadata_mdl);metadata_mdl.extend(bytes(80))
    struct.pack_into('<fii',metadata_mdl,event_table,0.25,-7,0x400)
    event_options='say "test"\\path\n'
    metadata_mdl[event_table+12:event_table+12+len(event_options)]=event_options.encode()
    event_name='event "named"'
    struct.pack_into('<i',metadata_mdl,event_table+76,len(metadata_mdl)-event_table)
    metadata_mdl.extend(event_name.encode()+b'\0')
    struct.pack_into('<ii',metadata_mdl,sequence_table+24,1,event_table-sequence_table)
    metadata_sequences=[dict(row) for row in expected_sequences]
    metadata_sequences[0].update(declaredEventCount=1,events=[{'cycle':0.25,'event':-7,'type':0x400,'options':event_options,'name':event_name}])
    layer_table=len(metadata_mdl)
    metadata_mdl.extend(struct.pack('<hhIffff',1,-1,0x80000000,0.125,0.25,0.75,1.0))
    struct.pack_into('<ii',metadata_mdl,sequence_table+148,1,layer_table-sequence_table)
    metadata_sequences[0]['autolayers']=[{'sequence':1,'pose':-1,'flags':0x80000000,'start':0.125,'peak':0.25,'tail':0.75,'end':1.0}]
    struct.pack_into('<i',metadata_mdl,76,len(metadata_mdl))
    metadata_input=root/'metadata.mdl'; metadata_input.write_bytes(metadata_mdl)
    metadata_out=root/'metadata-out'
    metadata_result=run([metadata_input,inputs[1],inputs[2],metadata_out])
    assert metadata_result.returncode==0,metadata_result.stderr
    metadata_qc=(metadata_out/'model.qc').read_text()
    dependency_report=json.loads((metadata_out/'extraction-report.json').read_text())
    assert dependency_report['includedModels']==expected_includes
    assert dependency_report['localSequences']==metadata_sequences
    # Inventory never follows an out-of-range sequence label.
    broken_sequence=bytearray(metadata_mdl)
    struct.pack_into('<i',broken_sequence,sequence_table+4,0x7fffffff)
    broken_sequence_path=root/'broken-sequence.mdl';broken_sequence_path.write_bytes(broken_sequence)
    broken_sequence_out=root/'broken-sequence-out'
    assert run([broken_sequence_path,inputs[1],inputs[2],broken_sequence_out]).returncode!=0
    assert not broken_sequence_out.exists()
    for field,value in ((8,0x7fffffff),(28,0x7fffffff),(24,-1),(56,-1),(60,0x7fffffff),(68,0),(72,1000001),(156,0x7fffffff),(148,-1),(152,0x7fffffff)):
        broken=bytearray(metadata_mdl)
        struct.pack_into('<i',broken,sequence_table+field,value)
        path=root/f'bad-sequence-field-{field}.mdl';path.write_bytes(broken)
        target=root/f'bad-sequence-field-{field}'
        assert run([path,inputs[1],inputs[2],target]).returncode!=0
        assert not target.exists()
    for index_value in (-1,struct.unpack_from('<I',metadata_mdl,180)[0]):
        broken=bytearray(metadata_mdl)
        indices=sequence_table+struct.unpack_from('<i',broken,sequence_table+60)[0]
        struct.pack_into('<h',broken,indices,index_value)
        path=root/f'bad-animation-index-{index_value}.mdl';path.write_bytes(broken)
        target=root/f'bad-animation-index-{index_value}'
        assert run([path,inputs[1],inputs[2],target]).returncode!=0
        assert not target.exists()
    for label,offset,payload in (
        ('cycle',event_table,struct.pack('<I',0x7fc00000)),
        ('options',event_table+12,b'x'*64),
        ('name',event_table+76,struct.pack('<i',0x7fffffff))):
        broken=bytearray(metadata_mdl);broken[offset:offset+len(payload)]=payload
        path=root/f'bad-event-{label}.mdl';path.write_bytes(broken)
        target=root/f'bad-event-{label}'
        assert run([path,inputs[1],inputs[2],target]).returncode!=0
        assert not target.exists()
    for field in (8,12,16,20):
        broken=bytearray(metadata_mdl)
        struct.pack_into('<I',broken,layer_table+field,0x7fc00000)
        path=root/f'bad-autolayer-{field}.mdl';path.write_bytes(broken)
        target=root/f'bad-autolayer-{field}'
        assert run([path,inputs[1],inputs[2],target]).returncode!=0
        assert not target.exists()
    for bits in (0x7fc00000,0x7f800000):
        broken=bytearray(metadata_mdl)
        weight_table=sequence_table+struct.unpack_from('<i',broken,sequence_table+156)[0]
        struct.pack_into('<I',broken,weight_table,bits)
        path=root/f'bad-sequence-weight-{bits}.mdl';path.write_bytes(broken)
        target=root/f'bad-sequence-weight-{bits}'
        assert run([path,inputs[1],inputs[2],target]).returncode!=0
        assert not target.exists()
    assert dependency_report['includeDependenciesResolved'] is False
    assert 'included model dependencies were not resolved' in dependency_report['recompileBlockers']
    assert '$includemodel' not in metadata_qc
    # A malformed owner-relative name must fail before any publication.
    broken_include=bytearray(metadata_mdl)
    struct.pack_into('<i',broken_include,include_table+4,0x7fffffff)
    broken_include_path=root/'broken-include.mdl';broken_include_path.write_bytes(broken_include)
    broken_include_out=root/'broken-include-out'
    assert run([broken_include_path,inputs[1],inputs[2],broken_include_out]).returncode!=0
    assert not broken_include_out.exists()
    assert [line for line in metadata_qc.splitlines() if line.startswith('$bonemerge ')]==expected_merge
    assert [line for line in metadata_qc.splitlines() if line.startswith('$screenalign ')]==expected_screen
    for line in ('$eyeposition 2.5 -1.25 3.75','$illumposition 5.25 -4.5 6.75','$bbox -7 -8 -9 10 11 12','$cbox -1 -2 -3 4 5 6'):
        assert line in metadata_qc,(line,metadata_qc)
    import math
    recovered_deflection=float(next(line.split()[1] for line in metadata_qc.splitlines() if line.startswith('$maxeyedeflection ')))
    assert abs(recovered_deflection-math.degrees(math.acos(0.5)))<1e-5
    assert report['partial'] and report['bones'] == 125 and report['triangles'] == 41194
    assert report['sequenceSemanticsRecovered'] is False and report['recompileReady'] is False
    assert 'sequence semantics were not reconstructed' in report['recompileBlockers']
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
    import re
    qc_names=[m.group(1).casefold() for m in re.finditer(r'^\$(?:bodygroup|body)\s+"([^"]+)"', (out/'model.qc').read_text(), re.M)]
    assert len(qc_names)==len(set(qc_names)),qc_names
    assert qc_names==['body_0_model_0','body_1_model_0'],qc_names
    # Unemitted PC bodypart names must not reserve generated QC symbols.
    # Case variants and an existing suffix must leave both file mappings intact.
    body_count,body_table=struct.unpack_from('<II',inputs[0].read_bytes(),232)
    assert body_count==2
    for case,body_names in enumerate((('BODY_0_MODEL_0','body_1_model_0'),
                                      ('body_0_model_0_2','BODY_0_MODEL_0'))):
        renamed=bytearray(inputs[0].read_bytes())
        for index,name in enumerate(body_names):
            owner=body_table+index*16
            position=len(renamed);renamed.extend(name.encode()+b'\0')
            struct.pack_into('<i',renamed,owner,position-owner)
        struct.pack_into('<i',renamed,76,len(renamed))
        renamed_input=root/f'renamed-{case}.mdl';renamed_input.write_bytes(renamed)
        renamed_out=root/f'renamed-{case}'
        renamed_result=run([renamed_input,inputs[1],inputs[2],renamed_out])
        assert renamed_result.returncode==0,renamed_result.stderr
        assert (renamed_out/'model.qc').read_bytes()==(out/'model.qc').read_bytes()
        for smd in smds:
            assert (renamed_out/smd.name).read_bytes()==smd.read_bytes()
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
