"""Host experimental publication and failure contracts; not engine acceptance."""
import pathlib
import shutil
import struct
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory() as tmp:
    root=pathlib.Path(tmp)
    output=root/'out'
    cmd=[sys.argv[1],'experimental-build',str(pathlib.Path(sys.argv[2])/'two-bone/model.qc'),str(output)]
    subprocess.run(cmd,check=True)
    files={p.name:p.read_bytes() for p in output.iterdir()}
    assert set(files)=={'model.mdl','model.vvd','model.dx90.vtx'}
    checks=[struct.unpack_from('<I',files[n],offset)[0] for n,offset in [('model.mdl',8),('model.vvd',8),('model.dx90.vtx',16)]]
    assert len(set(checks))==1
    assert subprocess.run(cmd,capture_output=True).returncode==1
    assert files=={p.name:p.read_bytes() for p in output.iterdir()}
    # optimize.cpp's shader-strip numBones is max vertex influences (2 here),
    # independent of the palette's distinct-bone count. Reject both under/overclaims.
    vtx=files['model.dx90.vtx']
    def rel(data, owner, field):
        return owner+struct.unpack_from('<i',data,owner+field)[0]
    body=struct.unpack_from('<I',vtx,32)[0]
    model=rel(vtx,body,4); lod=rel(vtx,model,4)
    mesh=rel(vtx,lod,4); group=rel(vtx,mesh,4); strip=rel(vtx,group,20)
    assert struct.unpack_from('<H',vtx,strip+16)[0]==2
    for blend in (1,3):
        corrupted=bytearray(vtx);struct.pack_into('<H',corrupted,strip+16,blend)
        bad_vtx=root/f'blend-{blend}.vtx';bad_vtx.write_bytes(corrupted)
        rejected_blend=root/f'blend-{blend}-project'
        result=subprocess.run([sys.argv[1],'experimental-decompile',str(output/'model.mdl'),str(output/'model.vvd'),str(bad_vtx),str(rejected_blend)],capture_output=True)
        assert result.returncode==1 and not rejected_blend.exists()
    # FileHeader_t points to one MaterialReplacementListHeader_t per LOD.
    # Nonempty substitutions are outside the generated recovery profile.
    replacements=struct.unpack_from('<I',vtx,24)[0]
    assert struct.unpack_from('<2I',vtx,replacements)==(0,0)
    substitutions=bytearray(vtx)
    entry=len(substitutions)
    substitutions.extend(struct.pack('<hi',0,6)+b'replacement/material\0')
    struct.pack_into('<2I',substitutions,replacements,1,entry-replacements)
    replacement_cases=[('nonempty',substitutions)]
    for name,at,value in [('table-outside',24,len(vtx)-4),('table-header',24,0),
                          ('negative-count',replacements,0xffffffff),
                          ('dangling-offset',replacements+4,8)]:
        corrupted=bytearray(vtx);struct.pack_into('<I',corrupted,at,value)
        replacement_cases.append((name,corrupted))
    for name,payload in replacement_cases:
        bad_vtx=root/f'replacements-{name}.vtx';bad_vtx.write_bytes(payload)
        rejected_replacements=root/f'replacements-{name}-project'
        result=subprocess.run([sys.argv[1],'experimental-decompile',str(output/'model.mdl'),str(output/'model.vvd'),str(bad_vtx),str(rejected_replacements)],capture_output=True)
        assert result.returncode==1 and not rejected_replacements.exists(), name
    # Header hardware limits constrain actual strip state and triangle influences.
    # This fixture uses two bones, including a two-weight vertex.
    limit_cases=[('strip-zero',8,'H',0),('strip-too-large',8,'H',129),
                 ('triangle-zero',10,'H',0),('triangle-too-large',10,'H',10),
                 ('vertex-zero',12,'I',0),('vertex-too-large',12,'I',4),
                 ('vertex-underclaim',12,'I',1),('triangle-underclaim',10,'H',1)]
    # Keep triangle<=strip so this case exercises the actual palette slot bound.
    strip_underclaim=bytearray(vtx);struct.pack_into('<HH',strip_underclaim,8,1,1)
    hardware_cases=[('strip-underclaim',strip_underclaim)]
    for name,at,fmt,value in limit_cases:
        corrupted=bytearray(vtx);struct.pack_into('<'+fmt,corrupted,at,value)
        hardware_cases.append((name,corrupted))
    for name,payload in hardware_cases:
        bad_vtx=root/f'limits-{name}.vtx';bad_vtx.write_bytes(payload)
        target=root/f'limits-{name}-project'
        result=subprocess.run([sys.argv[1],'experimental-decompile',str(output/'model.mdl'),str(output/'model.vvd'),str(bad_vtx),str(target)],capture_output=True)
        assert result.returncode==1 and not target.exists(), name
    # Limits are ceilings, not required observed maxima: 2 is valid instead of 3.
    tighter=bytearray(vtx);struct.pack_into('<I',tighter,12,2)
    tighter_path=root/'tighter.vtx';tighter_path.write_bytes(tighter)
    subprocess.run([sys.argv[1],'experimental-decompile',str(output/'model.mdl'),str(output/'model.vvd'),str(tighter_path),str(root/'tighter-project')],check=True,capture_output=True)
    # VVD tangent frames must be validated before SMD recovery regenerates them.
    vvd=files['model.vvd'];tangent_start=struct.unpack_from('<I',vvd,60)[0]
    tangent_cases=[('nan',(float('nan'),0,0,1)),('infinite',(float('inf'),0,0,1)),
                   ('length',(2,0,0,1)),('parallel',(0,0,1,1)),
                   ('handedness',(1,0,0,0)),('zero-negative',(0,0,0,-1))]
    for name,frame in tangent_cases:
        corrupted=bytearray(vvd);struct.pack_into('<4f',corrupted,tangent_start,*frame)
        bad_vvd=root/f'tangent-{name}.vvd';bad_vvd.write_bytes(corrupted)
        target=root/f'tangent-{name}-project'
        result=subprocess.run([sys.argv[1],'experimental-decompile',str(output/'model.mdl'),str(bad_vvd),str(output/'model.dx90.vtx'),str(target)],capture_output=True)
        assert result.returncode==1 and not target.exists(), name
    # Source's redundant-state pass spans stripgroups within a bodypart.
    # Build two meshes/groups with the same palette, remove the second load,
    # and verify recovery consumes the inherited hardware slot.
    two_group=root/'two-groups';shutil.copytree(pathlib.Path(sys.argv[2])/'two-bone',two_group)
    two_qc=two_group/'model.qc';two_text=two_qc.read_text()
    body_line=next(line for line in two_text.splitlines() if line.startswith('$body '))
    two_qc.write_text(two_text.replace(body_line,'$bodygroup "choices" { studio "reference.smd" studio "reference.smd" }'))
    two_output=root/'two-groups-built'
    subprocess.run([sys.argv[1],'experimental-build',str(two_qc),str(two_output)],check=True,capture_output=True)
    inherited=bytearray((two_output/'model.dx90.vtx').read_bytes())
    body=struct.unpack_from('<I',inherited,32)[0];model=rel(inherited,body,4);lod=rel(inherited,model,4)
    first_body=struct.unpack_from('<I',inherited,32)[0]
    second_model=rel(inherited,first_body,4)+8;second_lod=rel(inherited,second_model,4)
    second_mesh=rel(inherited,second_lod,4);second_group=rel(inherited,second_mesh,4);second_strip=rel(inherited,second_group,20)
    assert struct.unpack_from('<I',inherited,second_strip+19)[0]==2
    struct.pack_into('<I',inherited,second_strip+19,0)
    inherited_path=root/'inherited-state.vtx';inherited_path.write_bytes(inherited)
    inherited_project=root/'inherited-state-project'
    subprocess.run([sys.argv[1],'experimental-decompile',str(two_output/'model.mdl'),str(two_output/'model.vvd'),str(inherited_path),str(inherited_project)],check=True,capture_output=True)
    assert len(list(inherited_project.glob('body_*.smd')))==2
    # Each bodypart starts with empty hardware state.
    reset=bytearray(inherited);first_body=struct.unpack_from('<I',reset,32)[0]
    first_model=rel(reset,first_body,4);first_lod=rel(reset,first_model,4)
    first_mesh=rel(reset,first_lod,4);first_group=rel(reset,first_mesh,4);first_strip=rel(reset,first_group,20)
    struct.pack_into('<I',reset,first_strip+19,0)
    reset_path=root/'missing-initial-state.vtx';reset_path.write_bytes(reset)
    reset_project=root/'missing-initial-state-project'
    result=subprocess.run([sys.argv[1],'experimental-decompile',str(two_output/'model.mdl'),str(two_output/'model.vvd'),str(reset_path),str(reset_project)],capture_output=True)
    assert result.returncode==1 and not reset_project.exists()
    # Source permits no derivative: zero tangent with positive handedness.
    zero=bytearray(vvd);struct.pack_into('<4f',zero,tangent_start,0,0,0,1)
    zero_path=root/'zero-tangent.vvd';zero_path.write_bytes(zero)
    subprocess.run([sys.argv[1],'experimental-decompile',str(output/'model.mdl'),str(zero_path),str(output/'model.dx90.vtx'),str(root/'zero-tangent-project')],check=True,capture_output=True)
    # Studio_SetRootLOD consumes mesh.vertexdata.numLODVertexes, not merely
    # mesh.numvertices. Every slot repeats the count in this single-LOD profile.
    mdl=files['model.mdl'];mdl_body=struct.unpack_from('<I',mdl,236)[0]
    mdl_model=rel(mdl,mdl_body,12);mdl_mesh=rel(mdl,mdl_model,76)
    mesh_vertices=struct.unpack_from('<I',mdl,mdl_mesh+8)[0]
    assert struct.unpack_from('<8I',mdl,mdl_mesh+52)==(mesh_vertices,)*8
    for level in range(8):
        for name,value in [('zero',0),('under',mesh_vertices-1),
                           ('over',mesh_vertices+1),('negative',0xffffffff)]:
            corrupted=bytearray(mdl)
            struct.pack_into('<I',corrupted,mdl_mesh+52+level*4,value)
            bad_mdl=root/f'mesh-lod-{level}-{name}.mdl';bad_mdl.write_bytes(corrupted)
            target=root/f'mesh-lod-{level}-{name}-project'
            result=subprocess.run([sys.argv[1],'experimental-decompile',str(bad_mdl),str(output/'model.vvd'),str(output/'model.dx90.vtx'),str(target)],capture_output=True)
            assert result.returncode==1 and 'mesh LOD vertex counts differ' in result.stderr.decode() and not target.exists(), (level,name)
    # Base-LOD switchPoint is also consumed when the first model is blank.
    blank_group=root/'blank-first';shutil.copytree(pathlib.Path(sys.argv[2])/'two-bone',blank_group)
    blank_qc=blank_group/'model.qc'
    text=blank_qc.read_text()
    body_line=next(line for line in text.splitlines() if line.startswith('$body '))
    blank_qc.write_text(text.replace(body_line,'$bodygroup "body" { blank studio "reference.smd" }'))
    blank_output=root/'blank-first-built'
    subprocess.run([sys.argv[1],'experimental-build',str(blank_qc),str(blank_output)],check=True,capture_output=True)
    for label,source in [('geometry',output),('blank',blank_output)]:
        payload=(source/'model.dx90.vtx').read_bytes()
        first_body=struct.unpack_from('<I',payload,32)[0]
        first_model=rel(payload,first_body,4);first_lod=rel(payload,first_model,4)
        assert struct.unpack_from('<f',payload,first_lod+8)[0]==0
        for name,value in [('positive',10),('negative',-1),('nan',float('nan')),('infinite',float('inf'))]:
            corrupted=bytearray(payload);struct.pack_into('<f',corrupted,first_lod+8,value)
            bad=root/f'switch-{label}-{name}.vtx';bad.write_bytes(corrupted)
            target=root/f'switch-{label}-{name}-project'
            result=subprocess.run([sys.argv[1],'experimental-decompile',str(source/'model.mdl'),str(source/'model.vvd'),str(bad),str(target)],capture_output=True)
            assert result.returncode==1 and not target.exists(), (label,name)
        # IEEE negative zero has the same base-LOD meaning.
        negative_zero=bytearray(payload);struct.pack_into('<I',negative_zero,first_lod+8,0x80000000)
        valid=root/f'switch-{label}-negative-zero.vtx';valid.write_bytes(negative_zero)
        subprocess.run([sys.argv[1],'experimental-decompile',str(source/'model.mdl'),str(source/'model.vvd'),str(valid),str(root/f'switch-{label}-negative-zero-project')],check=True,capture_output=True)
    project=root/'project'
    decompile=[sys.argv[1],'experimental-decompile',str(output/'model.mdl'),str(output/'model.vvd'),str(output/'model.dx90.vtx'),str(project)]
    subprocess.run(decompile,check=True)
    sources={p.name:p.read_bytes() for p in project.iterdir()}
    assert set(sources)=={'model.qc','body_0.smd','animation_0.smd'}
    assert b'fps 30' in sources['model.qc'] and sources['body_0.smd'].startswith(b'version 1\n')
    joint_project=root/'joint-project';shutil.copytree(pathlib.Path(sys.argv[2])/'two-bone',joint_project)
    joint_qc=(joint_project/'model.qc').read_text()+'\n$surfaceprop metal\n$jointsurfaceprop root rubber\n'
    (joint_project/'model.qc').write_text(joint_qc)
    joint_built=root/'joint-built'
    subprocess.run([sys.argv[1],'experimental-build',str(joint_project/'model.qc'),str(joint_built)],check=True,capture_output=True)
    joint_mdl=(joint_built/'model.mdl').read_bytes();joint_bones=struct.unpack_from('<I',joint_mdl,160)[0]
    root_surface=joint_bones+struct.unpack_from('<I',joint_mdl,joint_bones+176)[0]
    child_surface=joint_bones+216+struct.unpack_from('<I',joint_mdl,joint_bones+216+176)[0]
    assert joint_mdl[root_surface:joint_mdl.index(0,root_surface)]==b'rubber'
    assert joint_mdl[child_surface:joint_mdl.index(0,child_surface)]==b'rubber'
    joint_export=root/'joint-export'
    subprocess.run([sys.argv[1],'experimental-decompile',str(joint_built/'model.mdl'),str(joint_built/'model.vvd'),str(joint_built/'model.dx90.vtx'),str(joint_export)],check=True,capture_output=True)
    joint_export_qc=(joint_export/'model.qc').read_text()
    assert '$jointsurfaceprop "root" "rubber"' in joint_export_qc and '$jointsurfaceprop "child"' not in joint_export_qc
    (joint_project/'model.qc').write_text(joint_qc+'$jointcontents root grate ladder\n')
    contents_built=root/'jointcontents-built'
    subprocess.run([sys.argv[1],'experimental-build',str(joint_project/'model.qc'),str(contents_built)],check=True,capture_output=True)
    contents_mdl=(contents_built/'model.mdl').read_bytes();contents_bones=struct.unpack_from('<I',contents_mdl,160)[0]
    assert struct.unpack_from('<I',contents_mdl,contents_bones+180)[0]==0x20000008
    assert struct.unpack_from('<I',contents_mdl,contents_bones+216+180)[0]==0x20000008
    contents_export=root/'jointcontents-export'
    subprocess.run([sys.argv[1],'experimental-decompile',str(contents_built/'model.mdl'),str(contents_built/'model.vvd'),str(contents_built/'model.dx90.vtx'),str(contents_export)],check=True,capture_output=True)
    contents_qc=(contents_export/'model.qc').read_text()
    assert '$jointcontents "root" grate notsolid ladder' in contents_qc and '$jointcontents "child"' not in contents_qc
    subprocess.run([sys.argv[1],'check',str(project/'model.qc')],check=True)
    subprocess.run([sys.argv[1],'experimental-build',str(project/'model.qc'),str(root/'rebuilt')],check=True)
    assert subprocess.run(decompile,capture_output=True).returncode==1
    assert sources=={p.name:p.read_bytes() for p in project.iterdir()}
    broken=bytearray(files['model.mdl']);struct.pack_into('<I',broken,240,1)
    bad=root/'unsupported.mdl';bad.write_bytes(broken)
    rejected=root/'rejected'
    assert subprocess.run([sys.argv[1],'experimental-decompile',str(bad),str(output/'model.vvd'),str(output/'model.dx90.vtx'),str(rejected)],capture_output=True).returncode==1
    assert not rejected.exists()
    # Independent offset/bit oracle from studio.h; not the production flag table.
    flag_project=root/'flags';shutil.copytree(pathlib.Path(sys.argv[2])/'two-bone',flag_project)
    original=(flag_project/'model.qc').read_text()
    bits={'$opaque':4,'$mostlyopaque':8,'$obsolete':512,'$noforcedfade':2048,
          '$forcephonemecrossfade':4096,'$ambientboost':65536,
          '$donotcastshadows':131072,'$casttextureshadows':262144}
    cases=[(name,bit) for name,bit in bits.items()]
    cases += [('$mostlyopaque $opaque $mostlyopaque',4),
              ('\n'.join(bits),sum(bits.values())-8)]
    for index,(commands,expected) in enumerate(cases):
        (flag_project/'model.qc').write_text(original+'\n'+commands+'\n')
        built=root/f'flags-built-{index}'
        subprocess.run([sys.argv[1],'experimental-build',str(flag_project/'model.qc'),str(built)],check=True,capture_output=True)
        assert struct.unpack_from('<I',(built/'model.mdl').read_bytes(),152)[0]==expected
        restored=root/f'flags-restored-{index}'
        subprocess.run([sys.argv[1],'experimental-decompile',str(built/'model.mdl'),str(built/'model.vvd'),str(built/'model.dx90.vtx'),str(restored)],check=True,capture_output=True)
        qc=(restored/'model.qc').read_text().splitlines()
        assert {name for name in bits if name in qc}=={name for name,bit in bits.items() if bit&expected}
        rebuilt=root/f'flags-rebuilt-{index}'
        subprocess.run([sys.argv[1],'experimental-build',str(restored/'model.qc'),str(rebuilt)],check=True,capture_output=True)
        assert struct.unpack_from('<I',(rebuilt/'model.mdl').read_bytes(),152)[0]==expected
    for index,invalid in enumerate([0x80000000,12]):
        broken=bytearray(files['model.mdl']);struct.pack_into('<I',broken,152,invalid)
        bad.write_bytes(broken); rejected=root/f'flags-invalid-{index}'
        assert subprocess.run([sys.argv[1],'experimental-decompile',str(bad),str(output/'model.vvd'),str(output/'model.dx90.vtx'),str(rejected)],capture_output=True).returncode==1
        assert not rejected.exists()
    # Header-space oracle is independent of the production metadata writer.
    metadata_qc=original+'\n$eyeposition 1 2 3\n$illumposition 4 5 6\n$bbox -9 -8 -7 10 11 12\n$cbox -6 -5 -4 7 8 9\n'
    (flag_project/'model.qc').write_text(metadata_qc)
    metadata_built=root/'metadata-built'
    subprocess.run([sys.argv[1],'experimental-build',str(flag_project/'model.qc'),str(metadata_built)],check=True,capture_output=True)
    metadata_bytes=(metadata_built/'model.mdl').read_bytes()
    assert struct.unpack_from('<18f',metadata_bytes,80)==(-2,1,3,-5,4,6,-9,-8,-7,10,11,12,-6,-5,-4,7,8,9)
    metadata_restored=root/'metadata-restored'
    subprocess.run([sys.argv[1],'experimental-decompile',str(metadata_built/'model.mdl'),str(metadata_built/'model.vvd'),str(metadata_built/'model.dx90.vtx'),str(metadata_restored)],check=True,capture_output=True)
    metadata_rebuilt=root/'metadata-rebuilt'
    subprocess.run([sys.argv[1],'experimental-build',str(metadata_restored/'model.qc'),str(metadata_rebuilt)],check=True,capture_output=True)
    assert (metadata_rebuilt/'model.mdl').read_bytes()[80:152]==metadata_bytes[80:152]
    for invalid_metadata in ['$bbox 1 0 0 -1 0 0','$illumposition 1 2 3 root','$eyeposition nan 1 2']:
        (flag_project/'model.qc').write_text(original+'\n'+invalid_metadata+'\n')
        assert subprocess.run([sys.argv[1],'experimental-build',str(flag_project/'model.qc'),str(root/'invalid-metadata')],capture_output=True).returncode==1
        assert not (root/'invalid-metadata').exists()
    # Preprocessor output must drive production compilation.
    (flag_project/'model.qc').write_text('$definevariable Mesh reference\n'+original.replace('"reference.smd"','$Mesh$.smd'))
    subprocess.run([sys.argv[1],'experimental-build',str(flag_project/'model.qc'),str(root/'variables-built')],check=True,capture_output=True)
    (flag_project/'model.qc').write_text('$scale 2\n'+original+'\n$renamebone root renamed\n')
    scaled_output=root/'scaled-output'
    subprocess.run([sys.argv[1],'experimental-build',str(flag_project/'model.qc'),str(scaled_output)],check=True,capture_output=True)
    scaled_vvd=(scaled_output/'model.vvd').read_bytes();scaled_start=struct.unpack_from('<I',scaled_vvd,56)[0]
    base_vvd=files['model.vvd'];base_start=struct.unpack_from('<I',base_vvd,56)[0]
    count=struct.unpack_from('<I',scaled_vvd,16)[0]
    for i in range(count):
        assert struct.unpack_from('<3f',scaled_vvd,scaled_start+i*48+16)==tuple(2*x for x in struct.unpack_from('<3f',base_vvd,base_start+i*48+16))
    scaled_mdl=(scaled_output/'model.mdl').read_bytes();bone_base=struct.unpack_from('<I',scaled_mdl,160)[0]
    bone_name=bone_base+struct.unpack_from('<I',scaled_mdl,bone_base)[0]
    assert scaled_mdl[bone_name:scaled_mdl.index(0,bone_name)]==b'renamed'
    (flag_project/'model.qc').write_text('$origin 1 2 3\n$upaxis y\n'+original)
    transformed=root/'transformed'
    subprocess.run([sys.argv[1],'experimental-build',str(flag_project/'model.qc'),str(transformed)],check=True,capture_output=True)
    transformed_vvd=(transformed/'model.vvd').read_bytes();transformed_start=struct.unpack_from('<I',transformed_vvd,56)[0]
    # Rz(90) Rx(90) (p-origin), compared with default Rz(90) p.
    for i in range(count):
        bx,by,bz=struct.unpack_from('<3f',base_vvd,base_start+i*48+16)
        expected=(bz-3,by-1,-bx-2)
        actual=struct.unpack_from('<3f',transformed_vvd,transformed_start+i*48+16)
        assert all(abs(a-b)<1e-5 for a,b in zip(actual,expected))
    transformed_project=root/'transformed-project'
    subprocess.run([sys.argv[1],'experimental-decompile',str(transformed/'model.mdl'),str(transformed/'model.vvd'),str(transformed/'model.dx90.vtx'),str(transformed_project)],check=True,capture_output=True)
    subprocess.run([sys.argv[1],'experimental-build',str(transformed_project/'model.qc'),str(root/'transformed-rebuilt')],check=True,capture_output=True)
    first=root/'content-first';second=root/'content-second';first.mkdir();second.mkdir()
    for source in flag_project.glob('*.smd'):shutil.copy2(source,second/source.name)
    (second/'shared.qci').write_text(original+'\n$renamebone root renamed\n')
    (first/'model.qc').write_text('$include shared.qci\n')
    search_args=['--content-root',str(first),'--content-root',str(second)]
    subprocess.run([sys.argv[1],'experimental-build',*search_args,str(first/'model.qc'),str(root/'search-built')],check=True,capture_output=True)
    assert subprocess.run([sys.argv[1],'check',str(first/'model.qc')],capture_output=True).returncode==1
    (first/'reference.smd').write_text('invalid first hit\n')
    assert subprocess.run([sys.argv[1],'check',*search_args,str(first/'model.qc')],capture_output=True).returncode==1
    # Directory-state semantics must reach the compiler, not just check_qc.
    nested=flag_project/'assets/nested';nested.mkdir(parents=True)
    for source in flag_project.glob('*.smd'): shutil.move(source,nested/source.name)
    path_qc=original.replace('$body', '$pushd nested\n$body',1)
    path_qc='$cd assets\n'+path_qc+'\n$popd\n'
    (flag_project/'model.qc').write_text(path_qc)
    subprocess.run([sys.argv[1],'experimental-build',str(flag_project/'model.qc'),str(root/'directory-built')],check=True,capture_output=True)
    (flag_project/'reference.smd').write_text('invalid root decoy\n')
    subprocess.run([sys.argv[1],'check',str(flag_project/'model.qc')],check=True,capture_output=True)
    subprocess.run([sys.argv[1],'experimental-build',str(flag_project/'model.qc'),str(root/'directory-decoy-built')],check=True,capture_output=True)
    (flag_project/'reference.smd').write_bytes((nested/'reference.smd').read_bytes())
    (nested/'reference.smd').write_text('invalid selected source\n')
    assert subprocess.run([sys.argv[1],'check',str(flag_project/'model.qc')],capture_output=True).returncode==1
    assert subprocess.run([sys.argv[1],'experimental-build',str(flag_project/'model.qc'),str(root/'directory-invalid-built')],capture_output=True).returncode==1
    assert not (root/'directory-invalid-built').exists()
    (flag_project/'model.qc').write_text(original+'\n$opaque unexpected\n')
    assert subprocess.run([sys.argv[1],'check',str(flag_project/'model.qc')],capture_output=True).returncode==1
    missing=root/'missing'
    result=subprocess.run([sys.argv[1],'experimental-build',str(root/'absent.qc'),str(missing)],capture_output=True)
    assert result.returncode==1 and not missing.exists()
