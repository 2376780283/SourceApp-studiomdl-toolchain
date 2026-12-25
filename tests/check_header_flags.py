"""Source studio header flag QC import/export contract."""
import pathlib,subprocess,sys,tempfile,struct
exe=sys.argv[1]
def run(*args,ok=True):
 p=subprocess.run([exe,*map(str,args)],capture_output=True,text=True)
 assert (p.returncode==0)==ok,(args,p.stdout,p.stderr)
with tempfile.TemporaryDirectory() as tmp:
 root=pathlib.Path(tmp);fixture=pathlib.Path(__file__).parent/'fixtures/two-bone';project=root/'project';project.mkdir()
 for f in fixture.iterdir():
  if f.is_file(): (project/f.name).write_bytes(f.read_bytes())
 qc=(project/'model.qc').read_text()
 for command,bit in (('$opaque',0x4),('$mostlyopaque',0x8),('$obsolete',0x200),
                     ('$staticprop',0x10),('$noforcedfade',0x800),('$forcephonemecrossfade',0x1000),
                     ('$ambientboost',0x10000),('$donotcastshadows',0x20000),('$casttextureshadows',0x40000)):
  (project/'model.qc').write_text(qc+'\n'+command+'\n')
  out=root/command[1:];run('experimental-build',project/'model.qc',out)
  data=(out/'model.mdl').read_bytes();flags=struct.unpack_from('<I',data,152)[0]
  assert flags==bit,(command,hex(flags))
  back=root/(command[1:]+'-back');run('experimental-decompile',out/'model.mdl',out/'model.vvd',out/'model.dx90.vtx',back)
  text=(back/'model.qc').read_text();assert text.splitlines().count(command)==1,(command,text)
  rebuilt=root/(command[1:]+'-rebuilt');run('experimental-build',back/'model.qc',rebuilt)
  rebuiltFlags=struct.unpack_from('<I',(rebuilt/'model.mdl').read_bytes(),152)[0]
  assert rebuiltFlags==flags,(command,hex(flags),hex(rebuiltFlags))
 # Source gives opaque precedence in either declaration order; repeats are idempotent.
 for i,commands in enumerate((
     '$opaque\n$mostlyopaque', '$mostlyopaque\n$opaque',
     '$mostlyopaque\n$opaque\n$mostlyopaque\n$opaque')):
  (project/'model.qc').write_text(qc+'\n$noforcedfade\n'+commands+'\n')
  out=root/('order-'+str(i));run('experimental-build',project/'model.qc',out)
  flags=struct.unpack_from('<I',(out/'model.mdl').read_bytes(),152)[0]
  assert flags==0x804,hex(flags)
 # Independent flags accumulate and survive export together.
 commands=['$opaque','$obsolete','$staticprop','$noforcedfade','$forcephonemecrossfade',
           '$ambientboost','$donotcastshadows','$casttextureshadows']
 (project/'model.qc').write_text(qc+'\n'+'\n'.join(commands*2)+'\n')
 out=root/'combined';run('experimental-build',project/'model.qc',out)
 expected=0x4|0x10|0x200|0x800|0x1000|0x10000|0x20000|0x40000
 assert struct.unpack_from('<I',(out/'model.mdl').read_bytes(),152)[0]==expected
 back=root/'combined-back';run('experimental-decompile',out/'model.mdl',out/'model.vvd',out/'model.dx90.vtx',back)
 text=(back/'model.qc').read_text()
 for command in commands: assert text.splitlines().count(command)==1,(command,text)
 rebuilt=root/'combined-rebuilt';run('experimental-build',back/'model.qc',rebuilt)
 assert struct.unpack_from('<I',(rebuilt/'model.mdl').read_bytes(),152)[0]==expected
