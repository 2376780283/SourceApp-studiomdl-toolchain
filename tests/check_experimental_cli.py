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
