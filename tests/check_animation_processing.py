"""Independent frame-command and legacy sequence metadata oracle."""
import math, pathlib, shutil, struct, subprocess, sys, tempfile
exe=sys.argv[1]
def run(*args,ok=True):
 p=subprocess.run([exe,*map(str,args)],capture_output=True,text=True)
 assert (p.returncode==0)==ok,(args,p.stdout,p.stderr)
 return p
with tempfile.TemporaryDirectory() as t:
 root=pathlib.Path(t);p=root/'src';shutil.copytree(pathlib.Path(__file__).parent/'fixtures/two-bone',p)
 source=(p/'reference.smd').read_text().split('triangles')[0]
 head=source.split('skeleton\n')[0]
 frames=['0 1 2 3 0.1 0.2 -0.3\n1 0 1 0 0.2 -0.1 0.4\n','0 -2 4 1 -0.2 0.3 0.1\n1 1 2 0 -0.4 0.2 0.1\n','0 3 -1 2 0.3 -0.2 0.4\n1 0 1 2 0.1 0.3 -0.2\n']
 def smd(values):return head+'skeleton\n'+''.join('time '+str(i)+'\n'+f for i,f in enumerate(values))+'end\n'
 (p/'motion.smd').write_text(smd(frames));base='$modelname model.mdl\n$body body reference.smd\n'
 def build(text,name):
  (p/'model.qc').write_text(base+text);out=root/name;run('experimental-build',p/'model.qc',out);return out
 cases=[('compress 2',frames[::2],15),('numframes 5',frames+[frames[-1]]*2,30),('numframes 2',frames[:2],30),('numframes 5 compress 2', [frames[0],frames[2],frames[2]],15),('compress 2 numframes 4',[frames[0]]+[frames[2]]*3,15),('startloop 1',[frames[1],frames[0],frames[1]],30),('loop',[frames[0],frames[1],frames[0]],30),('fudgeloop',frames+[frames[0]],30)]
 for i,(options,expected,fps) in enumerate(cases):
  out=build('$sequence test motion.smd '+options+'\n','case'+str(i))
  (p/'expected.smd').write_text(smd(expected))
  direct=build('$sequence test expected.smd fps '+str(fps)+(' loop' if 'loop' in options else '')+'\n','expected'+str(i))
  assert (out/'model.mdl').read_bytes()==(direct/'model.mdl').read_bytes(),options
 def skeleton(path):
  result=[]
  for line in path.read_text().split('skeleton\n')[1].split('end')[0].splitlines():
   if line.startswith('time '):result.append([])
   elif line.strip():result[-1].append(list(map(float,line.split())))
  return result
 # Global channels lock each root to its own first frame before ordered commands.
 for index,axes in enumerate(('X','Y','Z','XR','YR','ZR','X Y Z XR YR ZR')):
  locked=[]
  for frame in frames:
   lines=frame.splitlines();values=lines[0].split();initial=frames[0].splitlines()[0].split()
   for axis in axes.split():
    channel={'X':2,'Y':1,'Z':3,'XR':4,'YR':5,'ZR':6}[axis];values[channel]=initial[channel]
   lines[0]=' '.join(values);locked.append('\n'.join(lines)+'\n')
  (p/'locked.smd').write_text(smd(locked))
  actual=build('$sequence test motion.smd numframes 5 compress 2 '+axes+'\n','locked'+str(index))
  expected=build('$sequence test locked.smd numframes 5 compress 2\n','locked-direct'+str(index))
  assert (actual/'model.mdl').read_bytes()==(expected/'model.mdl').read_bytes(),axes
 # Two independent roots and transformed declarations: recovered poses are
 # converted back to engine coordinates before comparing locked channels.
 rootshead=head.replace('1 "child" 0','1 "child" -1')
 (p/'roots.smd').write_text(smd(frames).replace(head,rootshead,1))
 def enginechannels(pose):
  # Left Rz90 leaves nonsingular Euler X/Y and adds pi/2 to Z.
  return (-pose[2],pose[1],pose[3],pose[4],pose[5],math.atan2(math.sin(pose[6]+math.pi/2),math.cos(pose[6]+math.pi/2)))
 savedreference=(p/'reference.smd').read_text();(p/'reference.smd').write_text(savedreference.replace('1 "child" 0','1 "child" -1'))
 for index,axis in enumerate(('X','Y','Z','XR','YR','ZR')):
  channels=[]
  for masked,label in ((False,'unlocked'),(True,'locked')):
   out=build('$upaxis y\n$sequence roots roots.smd '+(axis if masked else '')+'\n','roots-'+label+axis)
   recovered=root/('roots-back-'+label+axis);run('experimental-decompile',out/'model.mdl',out/'model.vvd',out/'model.dx90.vtx',recovered)
   channels.append([[enginechannels(pose) for pose in frame] for frame in skeleton(recovered/'animation_0.smd')])
   if masked:
    run('experimental-build',recovered/'model.qc',root/('roots-again'+axis))
    run('experimental-export-sdk2013',out/'model.mdl',out/'model.vvd',out/'model.dx90.vtx',root/('roots-sdk'+axis))
  for frameIndex,frame in enumerate(channels[1]):
   for bone,pose in enumerate(frame):
    for channel,value in enumerate(pose):
     expected=channels[0][0 if channel==index else frameIndex][bone][channel]
     difference=value-expected
     if channel>=3:difference=math.atan2(math.sin(difference),math.cos(difference))
     assert abs(difference)<0.0002,(axis,frameIndex,bone,channel,value,expected)
 # $root chooses the second top-level bone globally, including declarations
 # placed after the sequence. The measured path must follow that root only.
 rootframes=['0 0 0 0 0 0 0\n1 0 0 0 0 0 0\n','0 1 0 0 0 0 0\n1 3 0 0 0 0 0\n','0 2 0 0 0 0 0\n1 6 0 0 0 0 0\n']
 (p/'rootmotion.smd').write_text(smd(rootframes).replace(head,rootshead,1))
 for label,option,distance in (('default','',2),('second','$root CHILD\n',6),('last','$root root\n$root child\n',6)):
  out=build('$sequence walk rootmotion.smd walkframe 2 LX LM\n'+option,'selected-root-'+label)
  data=(out/'model.mdl').read_bytes();a=struct.unpack_from('<I',data,184)[0]
  row=a+struct.unpack_from('<i',data,a+24)[0]
  assert struct.unpack_from('<ff',data,row+8)==(distance,distance)
  assert struct.unpack_from('<3f',data,row+32)==(0,distance,0)
  back=root/('selected-root-back-'+label);run('experimental-decompile',out/'model.mdl',out/'model.vvd',out/'model.dx90.vtx',back)
  rebuilt=root/('selected-root-again-'+label);run('experimental-build',back/'model.qc',rebuilt)
  second=(rebuilt/'model.mdl').read_bytes();aa=struct.unpack_from('<I',second,184)[0];rr=aa+struct.unpack_from('<i',second,aa+24)[0]
  assert data[row:row+44]==second[rr:rr+44]
  run('experimental-export-sdk2013',out/'model.mdl',out/'model.vvd',out/'model.dx90.vtx',root/('selected-root-sdk-'+label))
 # Global engine-axis extraction and renamed roots measure the same second root.
 for label,prefix in (('global','$root child\n'),('renamed','$renamebone child selected\n$root SELECTED\n')):
  out=build(prefix+'$sequence walk rootmotion.smd LY LM motionrollback 0\n','root-'+label)
  data=(out/'model.mdl').read_bytes();a=struct.unpack_from('<I',data,184)[0];row=a+struct.unpack_from('<i',data,a+24)[0]
  assert struct.unpack_from('<ff',data,row+8)==(6,6)
  assert struct.unpack_from('<3f',data,row+32)==(0,6,0)
 # Distinct root directions expose accidental use of the first root in rotateto.
 turning=['0 0 0 0 0 0 0\n1 0 0 0 0 0 0\n','0 1 0 0 0 0 0\n1 0 3 0 0 0 0\n','0 2 0 0 0 0 0\n1 0 6 0 0 0 0\n']
 (p/'rootturn.smd').write_text(smd(turning).replace(head,rootshead,1))
 out=build('$root child\n$sequence turn rootturn.smd rotateto 0\n','root-turn')
 back=root/'root-turn-back';run('experimental-decompile',out/'model.mdl',out/'model.vvd',out/'model.dx90.vtx',back)
 recovered=skeleton(back/'animation_0.smd')
 def namedposes(path):
  import shlex
  nodes=path.read_text().split('nodes\n')[1].split('end\n')[0].splitlines()
  names={int(parts[0]):parts[1] for parts in map(shlex.split,nodes)}
  return [{names[int(pose[0])]:pose for pose in frame} for frame in skeleton(path)]
 for i,frame in enumerate(namedposes(back/'animation_0.smd')):
  assert abs(frame['root'][1])<0.0002 and abs(frame['root'][2]+i)<0.0002
  assert abs(frame['child'][1]-3*i)<0.0002 and abs(frame['child'][2])<0.0002
 # Align uses the selected root's first-frame offset, then translates all roots.
 reference=['0 20 0 0 0 0 0\n1 7 0 0 0 0 0\n']*3
 (p/'rootalign.smd').write_text(smd(reference).replace(head,rootshead,1))
 out=build('$root child\n$animation ref rootalign.smd\n$sequence aligned rootmotion.smd alignto ref\n','root-align')
 back=root/'root-align-back';run('experimental-decompile',out/'model.mdl',out/'model.vvd',out/'model.dx90.vtx',back)
 for i,frame in enumerate(namedposes(back/'animation_0.smd')):
  assert abs(frame['root'][1]-(i+7))<0.0002 and abs(frame['child'][1]-(3*i+7))<0.0002
 for label,option in (('to','walkalignto 2 ref LX LM'),('frames','walkalign 2 ref LX LM 0 2')):
  out=build('$root child\n$animation ref rootalign.smd\n$sequence aligned rootmotion.smd '+option+'\n','root-walkalign-'+label)
  data=(out/'model.mdl').read_bytes();a=struct.unpack_from('<I',data,184)[0];row=a+struct.unpack_from('<i',data,a+24)[0]
  assert struct.unpack_from('<3f',data,row+32)==(0,-1,0)
 (p/'reference.smd').write_text(savedreference)
 # Hierarchy promotes child to a root; resolve selection after that edit.
 out=build('$hierarchy child ""\n$root child\n$sequence walk motion.smd walkframe 2 LX LM\n','root-promoted')
 (p/'reference.smd').write_text(savedreference.replace('1 "child" 0','1 "child" -1'))
 (p/'model.qc').write_text(base+'$hierarchy child root\n$root child\n$sequence walk rootmotion.smd\n')
 target=root/'root-demoted';run('experimental-build',p/'model.qc',target,ok=False);assert not target.exists()
 (p/'reference.smd').write_text(savedreference)
 for label,name in (('missing','absent'),('nonroot','child'),('empty','""')):
  (p/'model.qc').write_text(base+'$root '+name+'\n$sequence test motion.smd\n')
  target=root/('root-reject-'+label);run('experimental-build',p/'model.qc',target,ok=False);assert not target.exists()
 # Unconditional addlayer emits Source's zero-filled 24-byte record and
 # resolves forward sequence references case-insensitively.
 layers=build('$bbox -100 -100 -100 100 100 100\n$sequence base motion.smd addlayer OVERLAY\n$sequence overlay motion.smd predelta hidden\n','addlayer')
 data=(layers/'model.mdl').read_bytes();seq=struct.unpack_from('<I',data,192)[0]
 assert struct.unpack_from('<I',data,seq+148)[0]==1
 layer=seq+struct.unpack_from('<i',data,seq+152)[0]
 assert data[layer:layer+24]==struct.pack('<hhIffff',1,0,0,0,0,0,0)
 back=root/'addlayer-back';run('experimental-decompile',layers/'model.mdl',layers/'model.vvd',layers/'model.dx90.vtx',back)
 assert ' addlayer "overlay"' in (back/'model.qc').read_text()
 rebuilt=root/'addlayer-again';run('experimental-build',back/'model.qc',rebuilt)
 again=(rebuilt/'model.mdl').read_bytes();seq2=struct.unpack_from('<I',again,192)[0];layer2=seq2+struct.unpack_from('<i',again,seq2+152)[0]
 assert again[layer2:layer2+24]==data[layer:layer+24]
 run('experimental-export-sdk2013',layers/'model.mdl',layers/'model.vvd',layers/'model.dx90.vtx',root/'addlayer-sdk')
 for label,text in (('missing','$bbox -100 -100 -100 100 100 100\n$sequence a motion.smd addlayer missing'),('self','$bbox -100 -100 -100 100 100 100\n$sequence a motion.smd addlayer a'),('cycle','$bbox -100 -100 -100 100 100 100\n$sequence a motion.smd addlayer b\n$sequence b motion.smd addlayer a'),('bounds','$sequence a motion.smd addlayer b\n$sequence b motion.smd'),('budget','$bbox -100 -100 -100 100 100 100\n$sequence a motion.smd '+' '.join(['addlayer b']*33)+'\n$sequence b motion.smd')):
  (p/'model.qc').write_text(base+text+'\n');target=root/('addlayer-reject-'+label)
  run('experimental-build',p/'model.qc',target,ok=False);assert not target.exists()
 for field,value in ((148,33),(152,0x7fffffff)):
  damaged=bytearray(data);struct.pack_into('<I',damaged,seq+field,value);path=root/f'layer-bad-{field}.mdl';path.write_bytes(damaged)
  target=root/f'layer-bad-{field}';run('experimental-decompile',path,layers/'model.vvd',layers/'model.dx90.vtx',target,ok=False);assert not target.exists()
 for label,field,value in (('index',0,65535),('self',0,0),('flags',4,1),('range',8,0x7fc00000),('nonfinite-end',20,0x7f800000)):
  damaged=bytearray(data);struct.pack_into('<I',damaged,layer+field,value);path=root/f'layer-bad-{label}.mdl';path.write_bytes(damaged)
  target=root/f'layer-bad-{label}';run('experimental-decompile',path,layers/'model.vvd',layers/'model.dx90.vtx',target,ok=False);assert not target.exists()
 # Frame-driven layers share the ordered table, normalized by final parent
 # frame count (not the referenced layer's frame count).
 blend=build('$bbox -100 -100 -100 100 100 100\n$sequence base motion.smd numframes 5 addlayer overlay blendlayer OVERLAY 0.25 1 3 4 spline xfade noblend addlayer overlay\n$sequence overlay motion.smd predelta hidden\n','blendlayer')
 bd=(blend/'model.mdl').read_bytes();bs=struct.unpack_from('<I',bd,192)[0];bt=bs+struct.unpack_from('<i',bd,bs+152)[0]
 assert struct.unpack_from('<I',bd,bs+148)[0]==3
 assert bd[bt:bt+24]==struct.pack('<hhIffff',1,0,0,0,0,0,0)
 assert bd[bt+24:bt+48]==struct.pack('<hhIffff',1,0,0x2c0,0.0625,0.25,0.75,1)
 assert bd[bt+48:bt+72]==bd[bt:bt+24]
 bb=root/'blendlayer-back';run('experimental-decompile',blend/'model.mdl',blend/'model.vvd',blend/'model.dx90.vtx',bb)
 br=root/'blendlayer-again';run('experimental-build',bb/'model.qc',br)
 rd=(br/'model.mdl').read_bytes();rs=struct.unpack_from('<I',rd,192)[0];rt=rs+struct.unpack_from('<i',rd,rs+152)[0];assert rd[rt:rt+72]==bd[bt:bt+72]
 run('experimental-export-sdk2013',blend/'model.mdl',blend/'model.vvd',blend/'model.dx90.vtx',root/'blendlayer-sdk')
 sd=(root/'blendlayer-sdk'/'model.mdl').read_bytes();ss=struct.unpack_from('<I',sd,192)[0];st=ss+struct.unpack_from('<i',sd,ss+152)[0];assert sd[st:st+72]==bd[bt:bt+72]
 for label,field,bits in (('pose',0,0x10001),('pose-flag',4,0x400),('local-flag',4,0x1000),('pose-local',4,0x5000),('negative',8,0xbf800000),('unordered',12,0x3f800000),('out-of-cycle',20,0x40000000)):
  damaged=bytearray(bd);struct.pack_into('<I',damaged,bt+24+field,bits);path=root/f'blend-bad-{label}.mdl';path.write_bytes(damaged)
  target=root/f'blend-bad-{label}';run('experimental-decompile',path,blend/'model.vvd',blend/'model.dx90.vtx',target,ok=False);assert not target.exists()
 for index,options in enumerate(('0 1 3 2','-1 0 1 2','0 0 1 3','0 nan 1 2','0 0 1 2 local unsupported','0 0 1 2 poseparameter test')):
  (p/'model.qc').write_text(base+'$bbox -100 -100 -100 100 100 100\n$sequence a motion.smd blendlayer b '+options+'\n$sequence b motion.smd\n')
  target=root/f'blendlayer-invalid-{index}';run('experimental-build',p/'model.qc',target,ok=False);assert not target.exists()
 for label,definition in (
     ('one-frame','$sequence a motion.smd numframes 1 blendlayer b 0 0 0 0\n$sequence b motion.smd'),
     ('missing','$sequence a motion.smd blendlayer missing 0 0 1 2'),
     ('mixed-cycle','$sequence a motion.smd blendlayer b 0 0 1 2\n$sequence b motion.smd addlayer a'),
     ('shared-budget','$sequence a motion.smd '+' '.join(['addlayer b blendlayer b 0 0 1 2']*17)+'\n$sequence b motion.smd')):
  (p/'model.qc').write_text(base+'$bbox -100 -100 -100 100 100 100\n'+definition+'\n')
  target=root/f'blend-reject-{label}';run('experimental-build',p/'model.qc',target,ok=False);assert not target.exists()
 # Non-dyadic normalization must preserve the float32 table, not round to frames.
 fractional=build('$bbox -100 -100 -100 100 100 100\n$sequence a motion.smd numframes 8 blendlayer b 0.1 1.3 4.7 6.9\n$sequence b motion.smd\n','blend-fractional')
 fd=(fractional/'model.mdl').read_bytes();fs=struct.unpack_from('<I',fd,192)[0];ft=fs+struct.unpack_from('<i',fd,fs+152)[0]
 assert fd[ft:ft+24]==struct.pack('<hhIffff',1,0,0,0.1/7,1.3/7,4.7/7,6.9/7)
 fb=root/'blend-fractional-back';run('experimental-decompile',fractional/'model.mdl',fractional/'model.vvd',fractional/'model.dx90.vtx',fb)
 fr=root/'blend-fractional-again';run('experimental-build',fb/'model.qc',fr)
 rd=(fr/'model.mdl').read_bytes();rs=struct.unpack_from('<I',rd,192)[0];rt=rs+struct.unpack_from('<i',rd,rs+152)[0];assert rd[rt:rt+24]==fd[ft:ft+24]
 # Pose-driven layers store raw pose units, including negative ranges, and
 # work with a one-frame parent. Resolve a nonzero, forward-declared index.
 posed=build('$bbox -100 -100 -100 100 100 100\n$sequence a motion.smd numframes 1 blendlayer b -90 -30 30 90 poseparameter AIM spline\n$sequence b motion.smd\n$poseparameter unused 0 1\n$poseparameter aim -90 90\n','pose-layer')
 pd=(posed/'model.mdl').read_bytes();ps=struct.unpack_from('<I',pd,192)[0];pt=ps+struct.unpack_from('<i',pd,ps+152)[0]
 assert pd[pt:pt+24]==struct.pack('<hhIffff',1,1,0x4040,-90,-30,30,90)
 pb=root/'pose-layer-back';run('experimental-decompile',posed/'model.mdl',posed/'model.vvd',posed/'model.dx90.vtx',pb)
 assert 'poseparameter "aim"' in (pb/'model.qc').read_text()
 pr=root/'pose-layer-again';run('experimental-build',pb/'model.qc',pr)
 rd=(pr/'model.mdl').read_bytes();rs=struct.unpack_from('<I',rd,192)[0];rt=rs+struct.unpack_from('<i',rd,rs+152)[0];assert rd[rt:rt+24]==pd[pt:pt+24]
 sdk=root/'pose-layer-sdk';run('experimental-export-sdk2013',posed/'model.mdl',posed/'model.vvd',posed/'model.dx90.vtx',sdk)
 sd=(sdk/'model.mdl').read_bytes();ss=struct.unpack_from('<I',sd,192)[0];st=ss+struct.unpack_from('<i',sd,ss+152)[0];assert sd[st:st+24]==pd[pt:pt+24]
 for label,field,bits in (('index',0,0x180001),('flagless-index',4,0x40),('unordered',12,0x42c80000),('nonfinite',8,0x7f800000),('local',4,0x1040),('pose-local',4,0x5040)):
  damaged=bytearray(pd);struct.pack_into('<I',damaged,pt+field,bits);path=root/f'pose-layer-bad-{label}.mdl';path.write_bytes(damaged)
  target=root/f'pose-layer-bad-{label}';run('experimental-decompile',path,posed/'model.vvd',posed/'model.dx90.vtx',target,ok=False);assert not target.exists()
 for label,options in (('unknown','poseparameter missing'),('duplicate','poseparameter aim poseparameter aim'),('unsupported','poseparameter aim local unsupported')):
  (p/'model.qc').write_text(base+'$bbox -100 -100 -100 100 100 100\n$poseparameter aim -90 90\n$sequence a motion.smd blendlayer b -90 -30 30 90 '+options+'\n$sequence b motion.smd\n')
  target=root/f'pose-layer-reject-{label}';run('experimental-build',p/'model.qc',target,ok=False);assert not target.exists()
 # Local context requires both layer and parent sequence bits; mixed tables
 # preserve per-layer locality, and recovery reconstructs the parent bit.
 for mode,interval,suffix,flags in (('frame','0 0 1 2','',0x1000),('pose','-90 -30 30 90',' poseparameter aim',0x5000)):
  local=build('$bbox -100 -100 -100 100 100 100\n$poseparameter aim -90 90\n$sequence a motion.smd addlayer b blendlayer b '+interval+suffix+' local local\n$sequence b motion.smd\n','local-'+mode)
  ld=(local/'model.mdl').read_bytes();ls=struct.unpack_from('<I',ld,192)[0];lt=ls+struct.unpack_from('<i',ld,ls+152)[0]
  assert struct.unpack_from('<I',ld,ls+12)[0]==0x200
  assert struct.unpack_from('<I',ld,ls+212+12)[0]==0
  assert struct.unpack_from('<I',ld,lt+4)[0]==0
  assert struct.unpack_from('<I',ld,lt+28)[0]==flags
  lb=root/('local-back-'+mode);run('experimental-decompile',local/'model.mdl',local/'model.vvd',local/'model.dx90.vtx',lb)
  lr=root/('local-again-'+mode);run('experimental-build',lb/'model.qc',lr)
  rd=(lr/'model.mdl').read_bytes();rs=struct.unpack_from('<I',rd,192)[0];rt=rs+struct.unpack_from('<i',rd,rs+152)[0]
  assert rd[rt:rt+48]==ld[lt:lt+48] and struct.unpack_from('<I',rd,rs+12)[0]==0x200
  sdk=root/('local-sdk-'+mode);run('experimental-export-sdk2013',local/'model.mdl',local/'model.vvd',local/'model.dx90.vtx',sdk)
  sd=(sdk/'model.mdl').read_bytes();ss=struct.unpack_from('<I',sd,192)[0];st=ss+struct.unpack_from('<i',sd,ss+152)[0]
  assert sd[st:st+48]==ld[lt:lt+48] and struct.unpack_from('<I',sd,ss+12)[0]==0x200
  for label,at,bits in (('missing-parent',ls+12,0),('missing-layer',lt+28,flags&~0x1000),('orphan-parent',ls+212+12,0x200)):
   damaged=bytearray(ld);struct.pack_into('<I',damaged,at,bits);path=root/f'local-{mode}-{label}.mdl';path.write_bytes(damaged)
   target=root/f'local-{mode}-{label}';run('experimental-decompile',path,local/'model.vvd',local/'model.dx90.vtx',target,ok=False);assert not target.exists()
 # Source writes pose+local flags together. Runtime local blending ignores
 # the pose-parameter interval path, so preserve both raw flags/pose index
 # while limiting claims to binary metadata round-trip.
 pl=build('$bbox -100 -100 -100 100 100 100\n$poseparameter unused 0 1\n$poseparameter aim -90 90\n$sequence a motion.smd numframes 3 blendlayer b -90 -30 30 90 poseparameter aim local spline\n$sequence b motion.smd\n','pose-local-roundtrip')
 pld=(pl/'model.mdl').read_bytes();pls=struct.unpack_from('<I',pld,192)[0];plt=pls+struct.unpack_from('<i',pld,pls+152)[0]
 assert struct.unpack_from('<I',pld,plt+4)[0]==0x5040
 assert struct.unpack_from('<I',pld,plt)[0]>>16==1
 plb=root/'pose-local-back';run('experimental-decompile',pl/'model.mdl',pl/'model.vvd',pl/'model.dx90.vtx',plb)
 pla=root/'pose-local-again';run('experimental-build',plb/'model.qc',pla)
 pld2=(pla/'model.mdl').read_bytes();pls2=struct.unpack_from('<I',pld2,192)[0];plt2=pls2+struct.unpack_from('<i',pld2,pls2+152)[0]
 assert pld2[plt2:plt2+24]==pld[plt:plt+24] and struct.unpack_from('<I',pld2,pls2+12)[0]&0x200
 plsdk=root/'pose-local-sdk';run('experimental-export-sdk2013',pl/'model.mdl',pl/'model.vvd',pl/'model.dx90.vtx',plsdk)
 pld3=(plsdk/'model.mdl').read_bytes();pls3=struct.unpack_from('<I',pld3,192)[0];plt3=pls3+struct.unpack_from('<i',pld3,pls3+152)[0]
 assert pld3[plt3:plt3+24]==pld[plt:plt+24] and struct.unpack_from('<I',pld3,pls3+12)[0]&0x200
 # A later reference edits shared animation state; metadata is sequence-local.
 options='hidden snap autoplay realtime fadein 0.125 fadeout 0.75 activity ACT_TEST 3\n event 5004 0 "hello"\n event CUSTOM_EVENT 4 "tail"'
 out=build('$animation shared motion.smd\n$sequence first shared\n$sequence second shared { numframes 5 compress 2 fps 18\n'+options.replace(' 4 "tail"',' 2 "tail"')+'\n}\n','shared')
 d=(out/'model.mdl').read_bytes();u=lambda at:struct.unpack_from('<I',d,at)[0];f=lambda at:struct.unpack_from('<f',d,at)[0]
 anim=u(184);seq=u(192)
 assert [u(anim+i*100+16) for i in range(2)]==[3,3]
 assert [f(anim+i*100+8) for i in range(2)]==[9,9]
 assert u(seq+12)==0 and u(seq+212+12)==0x50a
 s=seq+212;assert f(s+104)==0.125 and f(s+108)==0.75 and u(s+20)==3 and u(s+24)==2
 def text(at):return d[at:d.index(b'\0',at)].decode()
 assert text(s+u(s+8))=='ACT_TEST'
 e=s+u(s+28);assert f(e)==0 and u(e+4)==5004 and u(e+8)==0 and text(e+12)=='hello'
 assert f(e+80)==1 and u(e+88)==0x400 and text(e+80+u(e+156))=='CUSTOM_EVENT' and text(e+92)=='tail'
 back=root/'back';run('experimental-decompile',out/'model.mdl',out/'model.vvd',out/'model.dx90.vtx',back)
 rebuilt=root/'rebuilt';run('experimental-build',back/'model.qc',rebuilt)
 second=root/'second';run('experimental-decompile',rebuilt/'model.mdl',rebuilt/'model.vvd',rebuilt/'model.dx90.vtx',second)
 assert (back/'model.qc').read_bytes()==(second/'model.qc').read_bytes()
 sdk=root/'sdk';run('experimental-export-sdk2013',out/'model.mdl',out/'model.vvd',out/'model.dx90.vtx',sdk)
 # Delta identity and subtract reconstruction in Source matrix space.
 delta=build('$animation basis motion.smd\n$sequence sub motion.smd { subtract basis 0\npost\n}\n$sequence linear motion.smd lineardelta\n$sequence spline motion.smd splinedelta\n$sequence zero motion.smd noanimation\n','delta')
 delta_back=root/'delta-back';run('experimental-decompile',delta/'model.mdl',delta/'model.vvd',delta/'model.dx90.vtx',delta_back)
 dd=(delta/'model.mdl').read_bytes();du=lambda at:struct.unpack_from('<I',dd,at)[0]
 for i in range(4):
  a=du(184)+i*100;s0=du(192)+i*212
  assert du(a+12)&4 and du(s0+12)&4 and dd[a+du(a+56)+1]==28
 zero=du(192)+3*212;assert du(zero+12)&32
 weights=zero+du(zero+156);assert struct.unpack_from('<2f',dd,weights)==(0,0)
 z=skeleton(delta_back/'animation_3.smd');assert len(z)==1 and all(abs(v)<1e-8 for p0 in z[0] for v in p0[1:])
 for i in (1,2):
  values=skeleton(delta_back/f'animation_{i}.smd')
  assert max(abs(v) for frame in (values[0],values[-1]) for p0 in frame for v in p0[1:])<0.0002
 # Independent quaternion product verifies noncommuting subtract rotations.
 def quat(p):
  x,y,z=[v/2 for v in p[4:7]];sx,cx=math.sin(x),math.cos(x);sy,cy=math.sin(y),math.cos(y);sz,cz=math.sin(z),math.cos(z)
  return (sx*cy*cz-cx*sy*sz,cx*sy*cz+sx*cy*sz,cx*cy*sz-sx*sy*cz,cx*cy*cz+sx*sy*sz)
 def product(a,b):
  x,y,z,w=a;X,Y,Z,W=b
  return (w*X+x*W+y*Z-z*Y,w*Y-x*Z+y*W+z*X,w*Z+x*Y-y*X+z*W,w*W-x*X-y*Y-z*Z)
 original=[[list(map(float,line.split())) for line in frame.splitlines()] for frame in frames]
 sub=skeleton(delta_back/'animation_0.smd')
 for i,frame in enumerate(sub):
  for b,pose in enumerate(frame):
   reconstructed=product(quat(original[0][b]),quat(pose));expected=quat(original[i][b])
   assert abs(sum(a*b0 for a,b0 in zip(reconstructed,expected)))>1-1e-7
   assert max(abs(pose[c]+original[0][b][c]-original[i][b][c]) for c in (1,2,3))<0.0002
 delta_rebuilt=root/'delta-rebuilt';run('experimental-build',delta_back/'model.qc',delta_rebuilt)
 delta_second=root/'delta-second';run('experimental-decompile',delta_rebuilt/'model.mdl',delta_rebuilt/'model.vvd',delta_rebuilt/'model.dx90.vtx',delta_second)
 assert (delta_back/'model.qc').read_bytes()==(delta_second/'model.qc').read_bytes()
 for path in delta_back.glob('animation_*.smd'):
  left,right=skeleton(path),skeleton(delta_second/path.name)
  assert len(left)==len(right) and max(abs(x-y) for a0,b0 in zip(left,right) for a1,b1 in zip(a0,b0) for x,y in zip(a1,b1))<0.0002
 # Named masks inherit descendants, preserve separate Delta position weight.
 weighted=build('$weightlist mask { "root" 0.5 posweight 0.25\n "child" 0.75\n}\n$sequence weighted motion.smd { weightlist mask\nsubtract basis 0\n}\n'.replace('$sequence weighted','$animation basis motion.smd\n$sequence weighted'),'weighted')
 wd=(weighted/'model.mdl').read_bytes();wu=lambda at:struct.unpack_from('<I',wd,at)[0];ws=wu(192);wa=ws+wu(ws+156)
 assert struct.unpack_from('<2f',wd,wa)==(0.5,0.75)
 wb=root/'weighted-back';run('experimental-decompile',weighted/'model.mdl',weighted/'model.vvd',weighted/'model.dx90.vtx',wb)
 wr=root/'weighted-rebuilt';run('experimental-build',wb/'model.qc',wr)
 wsdk=root/'weighted-sdk';run('experimental-export-sdk2013',weighted/'model.mdl',weighted/'model.vvd',weighted/'model.dx90.vtx',wsdk)
 defaults=build('$defaultweightlist { root 0.25\n}\n$weightlist inherited { root 0.5\n}\n$sequence default motion.smd\n$sequence inherited motion.smd weightlist inherited\n','defaults')
 df=(defaults/'model.mdl').read_bytes();ds=struct.unpack_from('<I',df,192)[0]
 for i,expected in enumerate((0.25,0.5)):
  owner=ds+i*212;table=owner+struct.unpack_from('<I',df,owner+156)[0]
  assert struct.unpack_from('<2f',df,table)==(expected,expected)
 # Ordered derivative translation and pre-subtract reverse translation.
 derivative=build('$sequence velocity motion.smd derivative 0.5\n','derivative')
 db=root/'derivative-back';run('experimental-decompile',derivative/'model.mdl',derivative/'model.vvd',derivative/'model.dx90.vtx',db)
 velocity=skeleton(db/'animation_0.smd')
 for i,frame in enumerate(velocity):
  for b,pose in enumerate(frame):
   assert max(abs(pose[c]-(original[i][b][c]-original[i-1][b][c])*0.5) for c in (1,2,3))<0.0002
 pre=build('$animation basis motion.smd\n$sequence pre motion.smd presubtract basis 0\n','pre')
 pb=root/'pre-back';run('experimental-decompile',pre/'model.mdl',pre/'model.vvd',pre/'model.dx90.vtx',pb)
 for i,frame in enumerate(skeleton(pb/'animation_0.smd')):
  for b,pose in enumerate(frame):
   expected=product(quat(original[i][b]),tuple(-v if c<3 else v for c,v in enumerate(quat(original[0][b]))))
   assert abs(sum(a*b0 for a,b0 in zip(quat(pose),expected)))>1-1e-7
   assert max(abs(pose[c]-original[0][b][c]+original[i][b][c]) for c in (1,2,3))<0.0002
 # Match right-multiplies every local rotation by inverse(first)*reference.
 # Noncommuting inputs distinguish multiplication order; translations stay intact.
 reference_frames=[frames[2],frames[1],frames[0]]
 (p/'match-reference.smd').write_text(smd(reference_frames))
 matched=build('$animation target match-reference.smd\n$sequence matched motion.smd match TARGET\n','matched')
 mb=root/'matched-back';run('experimental-decompile',matched/'model.mdl',matched/'model.vvd',matched/'model.dx90.vtx',mb)
 values=skeleton(mb/'animation_0.smd')
 for i,frame in enumerate(values):
  for b,pose in enumerate(frame):
   first=quat(original[0][b]);inverse=tuple(-v if c<3 else v for c,v in enumerate(first))
   correction=product(inverse,quat(original[2][b]));expected=product(quat(original[i][b]),correction)
   assert abs(sum(a*b0 for a,b0 in zip(quat(pose),expected)))>1-1e-7
   assert max(abs(pose[c]-original[i][b][c]) for c in (1,2,3))<0.0002
 # Ordered matching uses the first frame remaining after compression/cropping.
 cropped_match=build('$animation target match-reference.smd\n$sequence cropped motion.smd { frame 1 2\nmatch target\n}\n','matched-cropped')
 cb=root/'matched-cropped-back';run('experimental-decompile',cropped_match/'model.mdl',cropped_match/'model.vvd',cropped_match/'model.dx90.vtx',cb)
 for i,frame in enumerate(skeleton(cb/'animation_0.smd')):
  for b,pose in enumerate(frame):
   inverse=tuple(-v if c<3 else v for c,v in enumerate(quat(original[1][b])))
   expected=product(quat(original[i+1][b]),product(inverse,quat(original[2][b])))
   assert abs(sum(a*b0 for a,b0 in zip(quat(pose),expected)))>1-1e-7
 rebuilt_match=root/'matched-rebuilt';run('experimental-build',mb/'model.qc',rebuilt_match)
 match_sdk=root/'matched-sdk';run('experimental-export-sdk2013',matched/'model.mdl',matched/'model.vvd',matched/'model.dx90.vtx',match_sdk)
 masked=build('$weightlist mask { root 0\nchild 0.5\n}\n$animation target match-reference.smd\n$sequence masked motion.smd { weightlist mask\nmatch target\n}\n','matched-mask')
 mask_back=root/'matched-mask-back';run('experimental-decompile',masked/'model.mdl',masked/'model.vvd',masked/'model.dx90.vtx',mask_back)
 for i,frame in enumerate(skeleton(mask_back/'animation_0.smd')):
  for b,pose in enumerate(frame):
   expected=quat(original[i][b]) if b==0 else quat(values[i][b])
   assert abs(sum(a*b0 for a,b0 in zip(quat(pose),expected)))>1-1e-7
 # Explicit pose parameter descriptors retain engine-space ranges and loop periods.
 poses=build('$poseparameter yaw -90 90 wrap\n$poseparameter speed 0 10\n$poseparameter cycle 0 1 loop 2\n$sequence run motion.smd posecycle SPEED\n','pose-parameters')
 posedata=(poses/'model.mdl').read_bytes();pc,pb=struct.unpack_from('<2I',posedata,300);assert pc==3
 assert struct.unpack_from('<I3f',posedata,pb+4)==(1,-90,90,180)
 assert struct.unpack_from('<I3f',posedata,pb+24)==(0,0,10,0)
 assert struct.unpack_from('<I3f',posedata,pb+44)==(1,0,1,2)
 ps=struct.unpack_from('<I',posedata,192)[0];assert struct.unpack_from('<I',posedata,ps+12)[0]&128 and struct.unpack_from('<I',posedata,ps+184)[0]==1
 poseback=root/'pose-back';run('experimental-decompile',poses/'model.mdl',poses/'model.vvd',poses/'model.dx90.vtx',poseback)
 poseagain=root/'pose-again';run('experimental-build',poseback/'model.qc',poseagain)
 posedata2=(poseagain/'model.mdl').read_bytes();pb2=struct.unpack_from('<I',posedata2,304)[0]
 for i in range(3):assert posedata[pb+i*20+4:pb+i*20+20]==posedata2[pb2+i*20+4:pb2+i*20+20]
 posesdk=root/'pose-sdk';run('experimental-export-sdk2013',poses/'model.mdl',poses/'model.vvd',poses/'model.dx90.vtx',posesdk);assert (posesdk/'model.mdl').read_bytes()[pb:pb+60]==posedata[pb:pb+60]
 for idx,text in enumerate(('$poseparameter yaw 2 1\n','$poseparameter yaw 0 0 wrap\n','$poseparameter yaw 0 1 loop -2\n','$poseparameter yaw 0 1\n$poseparameter YAW 0 1\n')):
  invalidqc=p/'model.qc';invalidqc.write_text(base+text+'$sequence final motion.smd\n');target=root/f'bad-pose-qc-{idx}';run('experimental-build',invalidqc,target,ok=False);assert not target.exists()
 for idx,(at,value) in enumerate(((300,25),(304,len(posedata)+1),(pb,0x7fffffff),(pb+4,2),(pb+8,0x7fc00000),(pb+16,0),(ps+184,3))):
  broken=bytearray(posedata);struct.pack_into('<I',broken,at,value);bad=root/'bad-pose.mdl';bad.write_bytes(broken);target=root/f'bad-pose-{idx}';run('experimental-decompile',bad,poses/'model.vvd',poses/'model.dx90.vtx',target,ok=False);assert not target.exists()
 implicit=build('$sequence implicit motion.smd posecycle time\n','implicit-cycle-pose');implicitdata=(implicit/'model.mdl').read_bytes();assert struct.unpack_from('<I',implicitdata,300)[0]==1
 implicitback=root/'implicit-cycle-back';run('experimental-decompile',implicit/'model.mdl',implicit/'model.vvd',implicit/'model.dx90.vtx',implicitback);assert 'posecycle "time"' in (implicitback/'model.qc').read_text()
 # Parsed command lists copy supported ordered commands, including earlier references.
 listed=build('$cmdlist trim { numframes 4 compress 2 }\n$cmdlist nested { cmdlist TRIM rotateto 45 }\n$sequence listed motion.smd cmdlist nested\n','command-list')
 inline=build('$sequence listed motion.smd numframes 4 compress 2 rotateto 45\n','command-inline')
 assert (listed/'model.mdl').read_bytes()==(inline/'model.mdl').read_bytes()
 listedback=root/'command-list-back';run('experimental-decompile',listed/'model.mdl',listed/'model.vvd',listed/'model.dx90.vtx',listedback)
 listedagain=root/'command-list-again';run('experimental-build',listedback/'model.qc',listedagain)
 listedfinal=root/'command-list-final';run('experimental-decompile',listedagain/'model.mdl',listedagain/'model.vvd',listedagain/'model.dx90.vtx',listedfinal)
 beforeFrames=skeleton(listedback/'animation_0.smd');afterFrames=skeleton(listedfinal/'animation_0.smd');assert len(beforeFrames)==len(afterFrames)
 for before,after in zip(beforeFrames,afterFrames):
  assert len(before)==len(after)
  for a,b in zip(before,after):assert max(abs(x-y) for x,y in zip(a,b))<2e-4
 for idx,text in enumerate(('$cmdlist x { cmdlist x }\n','$cmdlist x { fps 12 }\n','$cmdlist x {}\n$cmdlist X {}\n','$cmdlist x { '+'numframes 2 '*129+'}\n','$sequence run motion.smd cmdlist missing\n')):
  invalidqc=p/'model.qc';invalidqc.write_text(base+text+'$sequence final motion.smd\n');target=root/f'bad-command-list-{idx}';run('experimental-build',invalidqc,target,ok=False);assert not target.exists()
 # Transition routing uses ordered breadth passes and applies skips last.
 transitions=build('$calctransitions\n$sequence ab motion.smd rtransition A B\n$sequence bc motion.smd transition B C\n$sequence cc motion.smd node C\n$skiptransition a c\n','transition-graph')
 data=(transitions/'model.mdl').read_bytes();count,graph,names=struct.unpack_from('<3I',data,248);assert count==3
 assert list(data[graph:graph+9])==[0,2,0,1,0,3,0,0,0]
 seq=struct.unpack_from('<I',data,192)[0];assert struct.unpack_from('<2I',data,seq+112)==(1,2) and struct.unpack_from('<I',data,seq+120)[0]==1
 back=root/'transition-back';run('experimental-decompile',transitions/'model.mdl',transitions/'model.vvd',transitions/'model.dx90.vtx',back)
 again=root/'transition-again';run('experimental-build',back/'model.qc',again)
 second=(again/'model.mdl').read_bytes();g2=struct.unpack_from('<I',second,252)[0];assert second[g2:g2+9]==data[graph:graph+9]
 sdk=root/'transition-sdk';run('experimental-export-sdk2013',transitions/'model.mdl',transitions/'model.vvd',transitions/'model.dx90.vtx',sdk)
 sdkbytes=(sdk/'model.mdl').read_bytes();assert sdkbytes[248:260]==data[248:260] and sdkbytes[graph:graph+9]==data[graph:graph+9]
 for offset,value in ((248,129),(graph,255),(seq+112,4),(seq+120,2)):
  broken=bytearray(data)
  if offset==graph:broken[offset]=value
  else:struct.pack_into('<I',broken,offset,value)
  bad=root/'bad-transition.mdl';bad.write_bytes(broken);target=root/'bad-transition';run('experimental-decompile',bad,transitions/'model.vvd',transitions/'model.dx90.vtx',target,ok=False);assert not target.exists()
 chain=build('$calctransitions\n$sequence ab motion.smd transition A B\n$sequence bc motion.smd transition B C\n$sequence cd motion.smd transition C D\n','transition-chain')
 chainbytes=(chain/'model.mdl').read_bytes();cg=struct.unpack_from('<I',chainbytes,252)[0];assert list(chainbytes[cg:cg+16])==[0,2,2,2,0,0,3,3,0,0,0,4,0,0,0,0]
 for idx,text in enumerate(('$toolchain_node A\n$toolchain_node a\n','$toolchain_node A\n$toolchain_route 1 1 2\n','$toolchain_node A\n$toolchain_route 1 1 0\n$calctransitions\n')):
  invalidqc=p/'model.qc';invalidqc.write_text(base+text+'$sequence run motion.smd\n');target=root/f'bad-transition-qc-{idx}';run('experimental-build',invalidqc,target,ok=False);assert not target.exists()
 # Translation movement keys: midpoint-derived acceleration, coordinate axes,
 # baked root samples, explicit path restoration and a second compilation.
 walkframes=['0 0 0 0 0 0 0\n1 0 1 0 0 0 0\n','0 1 0 0 0 0 0\n1 0 1 0 0 0 0\n','0 4 0 0 0 0 0\n1 0 1 0 0 0 0\n']
 (p/'walk.smd').write_text(smd(walkframes))
 for opt,expected_speed in [('LX',(0,8)),('LX LM',(4,4))]:
  suffix='linear' if 'LM' in opt else 'accelerated'
  walked=build('$sequence walk walk.smd walkframe 2 '+opt+'\n','walk-'+suffix)
  data=(walked/'model.mdl').read_bytes();a=struct.unpack_from('<I',data,184)[0];assert struct.unpack_from('<I',data,a+20)[0]==1
  row=a+struct.unpack_from('<I',data,a+24)[0];end,flags,v0,v1,angle,*vectors=struct.unpack_from('<II9f',data,row)
  assert end==2 and flags==(128|(4096 if 'LM' in opt else 0)) and angle==0
  assert (v0,v1)==expected_speed and vectors==[0,1,0,0,4,0],(opt,vectors)
  back=root/('walk-back-'+suffix);run('experimental-decompile',walked/'model.mdl',walked/'model.vvd',walked/'model.dx90.vtx',back)
  recovered=skeleton(back/'animation_0.smd');assert max(abs(recovered[i][0][1]-v) for i,v in enumerate((0,0,0) if suffix=='accelerated' else (0,-1,0)))<0.0002
  again=root/('walk-again-'+suffix);run('experimental-build',back/'model.qc',again)
  second=(again/'model.mdl').read_bytes();a2=struct.unpack_from('<I',second,184)[0];r2=a2+struct.unpack_from('<I',second,a2+24)[0]
  assert data[row:row+44]==second[r2:r2+44]
  for field,bits in ((0,0),(4,512),(8,0x7f800000),(20,0x40000000),(36,0x42c80000)):
   corrupt=bytearray(data);struct.pack_into('<I',corrupt,row+field,bits);badmdl=root/('bad-movement-'+suffix+'.mdl');badmdl.write_bytes(corrupt)
   target=root/'bad-movement-output';run('experimental-decompile',badmdl,walked/'model.vvd',walked/'model.dx90.vtx',target,ok=False);assert not target.exists()
  sdk=root/('walk-sdk-'+suffix);run('experimental-export-sdk2013',walked/'model.mdl',walked/'model.vvd',walked/'model.dx90.vtx',sdk)
 (p/'piecewise.smd').write_text(smd(walkframes+[walkframes[1].replace('0 1 0 0','0 8 0 0'),walkframes[2].replace('0 4 0 0','0 12 0 0')]))
 piece=build('$sequence piece piecewise.smd { walkframe 2 LX LM\nwalkframe 4 LX LM\n}\n','walk-piece')
 pieceback=root/'walk-piece-back';run('experimental-decompile',piece/'model.mdl',piece/'model.vvd',piece/'model.dx90.vtx',pieceback)
 for i,frame in enumerate(skeleton(pieceback/'animation_0.smd')):assert abs(frame[0][1]-(0,-1,0,0,0)[i])<0.0002
 pieceagain=root/'walk-piece-again';run('experimental-build',pieceback/'model.qc',pieceagain)
 pd=(piece/'model.mdl').read_bytes();pa=struct.unpack_from('<I',pd,184)[0];pr=pa+struct.unpack_from('<I',pd,pa+24)[0];assert struct.unpack_from('<I',pd,pa+20)[0]==2
 rd=(pieceagain/'model.mdl').read_bytes();ra=struct.unpack_from('<I',rd,184)[0];rr=ra+struct.unpack_from('<I',rd,ra+24)[0];assert pd[pr:pr+88]==rd[rr:rr+88]
 for options in ('walkframe 0 LX','walkframe 2 LXR','walkframe 2 LX numframes 1','predelta walkframe 2 LX','walkframe 2 LX walkframe 2 LX'):
  (p/'model.qc').write_text(base+'$sequence bad walk.smd '+options+'\n');result=subprocess.run([exe,'experimental-build',str(p/'model.qc'),str(root/'bad-walk')],capture_output=True,text=True);assert result.returncode!=0,(options,result.stdout,result.stderr);assert not (root/'bad-walk').exists()
 for index,options in enumerate(('walkframe 2 LX LM numframes 4','walkframe 2 LX LM rotateto 90','walkframe 2 LX LM fixuploop -1 1')):
  combined=build('$sequence combined walk.smd '+options+'\n','motion-command'+str(index))
  back=root/('motion-command-back'+str(index));run('experimental-decompile',combined/'model.mdl',combined/'model.vvd',combined/'model.dx90.vtx',back)
  again=root/('motion-command-again'+str(index));run('experimental-build',back/'model.qc',again)
  secondback=root/('motion-command-second'+str(index));run('experimental-decompile',again/'model.mdl',again/'model.vvd',again/'model.dx90.vtx',secondback)
  for left,right in zip(skeleton(back/'animation_0.smd'),skeleton(secondback/'animation_0.smd')):
   for a,b in zip(left,right):assert max(abs(x-y) for x,y in zip(a,b))<0.0002
 # Yaw path records preserve degrees, including midpoint-disambiguated >180 turns.
 for degrees in (90,270):
  frames=[f'0 {4*i/2} 0 0 0 0 {math.radians(degrees)*i/2}\n1 0 1 0 0 0 0\n' for i in range(3)]
  (p/'yawwalk.smd').write_text(smd(frames));yawwalk=build('$sequence yaw yawwalk.smd walkframe 2 LX LZR LM\n','yawwalk-'+str(degrees))
  data=(yawwalk/'model.mdl').read_bytes();a=struct.unpack_from('<I',data,184)[0];row=a+struct.unpack_from('<I',data,a+24)[0];assert abs(struct.unpack_from('<f',data,row+16)[0]-degrees)<0.0002
  back=root/('yaw-back'+str(degrees));run('experimental-decompile',yawwalk/'model.mdl',yawwalk/'model.vvd',yawwalk/'model.dx90.vtx',back)
  for frame in skeleton(back/'animation_0.smd'):assert abs(frame[0][6])<0.0002 and abs(frame[0][1])+abs(frame[0][2])<0.0002
  again=root/('yaw-again'+str(degrees));run('experimental-build',back/'model.qc',again)
  second=(again/'model.mdl').read_bytes();aa=struct.unpack_from('<I',second,184)[0];rr=aa+struct.unpack_from('<I',second,aa+24)[0];assert data[row:row+44]==second[rr:rr+44]
  sdk=root/('yaw-sdk'+str(degrees));run('experimental-export-sdk2013',yawwalk/'model.mdl',yawwalk/'model.vvd',yawwalk/'model.dx90.vtx',sdk)
 (p/'yawpiece.smd').write_text(smd([f'0 {x} {y} 0 0 0 {math.radians(angle)}\n1 0 1 0 0 0 0\n' for x,y,angle in ((0,0,0),(2,0,45),(4,0,90),(4,2,135),(4,4,180))]))
 yawpiece=build('$sequence piece yawpiece.smd { walkframe 2 LX LZR LM\nwalkframe 4 LX LY LZR LM\n}\n','yawpiece')
 data=(yawpiece/'model.mdl').read_bytes();a=struct.unpack_from('<I',data,184)[0];row=a+struct.unpack_from('<I',data,a+24)[0];assert struct.unpack_from('<I',data,a+20)[0]==2
 assert abs(struct.unpack_from('<f',data,row+44+16)[0]-180)<0.0002
 assert max(abs(a-b) for a,b in zip(struct.unpack_from('<3f',data,row+44+32),(-4,4,0)))<0.0002
 back=root/'yawpiece-back';run('experimental-decompile',yawpiece/'model.mdl',yawpiece/'model.vvd',yawpiece/'model.dx90.vtx',back)
 again=root/'yawpiece-again';run('experimental-build',back/'model.qc',again)
 # Reference-motion commands measure against the chosen reference root.
 (p/'walkref.smd').write_text(smd([frame.replace('0 0 0 0','0 2 0 0',1) for frame in walkframes]))
 for index,options in enumerate(('walkalignto 2 ref LX LM','walkalign 2 ref LX LM 0 2')):
  alignedwalk=build('$animation ref walkref.smd\n$sequence aligned walk.smd '+options+'\n','walkalign-'+str(index))
  data=(alignedwalk/'model.mdl').read_bytes();a=struct.unpack_from('<I',data,184)[0];row=a+struct.unpack_from('<I',data,a+24)[0]
  end,flags,v0,v1=struct.unpack_from('<II2f',data,row);assert (end,flags,v0,v1)==(2,4224,2,2)
  assert abs(struct.unpack_from('<f',data,row+36)[0]-2)<0.0002
  back=root/('walkalign-back'+str(index));run('experimental-decompile',alignedwalk/'model.mdl',alignedwalk/'model.vvd',alignedwalk/'model.dx90.vtx',back)
  again=root/('walkalign-again'+str(index));run('experimental-build',back/'model.qc',again)
  second=(again/'model.mdl').read_bytes();aa=struct.unpack_from('<I',second,184)[0];rr=aa+struct.unpack_from('<I',second,aa+24)[0];assert data[row:row+44]==second[rr:rr+44]
  sdk=root/('walkalign-sdk'+str(index));run('experimental-export-sdk2013',alignedwalk/'model.mdl',alignedwalk/'model.vvd',alignedwalk/'model.dx90.vtx',sdk)
 for options in ('walkalign 2 missing LX 0 2','walkalignto 2 ref LXR','walkalign 2 ref LX -1 2','walkalign 2 ref LX 0 99'):
  (p/'model.qc').write_text(base+'$animation ref walkref.smd\n$sequence bad walk.smd '+options+'\n');invalid=root/'invalid-walkalign';run('experimental-build',p/'model.qc',invalid,ok=False);assert not invalid.exists()
 inherited=build('$motionrollback 0\n$sequence inherited walk.smd LY LM\n','motionrollback-default')
 data=(inherited/'model.mdl').read_bytes();a=struct.unpack_from('<I',data,184)[0];row=a+struct.unpack_from('<I',data,a+24)[0];assert struct.unpack_from('<I',data,row)[0]==2
 # Sequence references update shared extraction settings before animation compilation.
 sharedwalk=build('$animation shared walk.smd\n$sequence first shared\n$sequence second shared LY LM motionrollback 0\n','shared-global-walk')
 shareddata=(sharedwalk/'model.mdl').read_bytes();a=struct.unpack_from('<I',shareddata,184)[0]
 assert struct.unpack_from('<I',shareddata,a+20)[0]==1
 row=a+struct.unpack_from('<I',shareddata,a+24)[0]
 assert struct.unpack_from('<2I',shareddata,row)==(2,4224)
 assert abs(struct.unpack_from('<f',shareddata,row+36)[0]-4)<0.0002
 # Global motion measures the final frame but removes the path by rollback end.
 for index,options in enumerate(('LY LM','LY LM motionrollback 0','LY motionrollback 0.03333333333333333','loop LY LM','startloop 1 LY LM')):
  globalwalk=build('$sequence global walk.smd '+options+'\n','global-walk'+str(index))
  data=(globalwalk/'model.mdl').read_bytes();a=struct.unpack_from('<I',data,184)[0];row=a+struct.unpack_from('<I',data,a+24)[0]
  end,flags=struct.unpack_from('<2I',data,row);assert end==(2 if 'loop' in options or 'motionrollback 0\n' in options+'\n' else 1),(options,end)
  assert flags&(128);assert abs(struct.unpack_from('<f',data,row+36)[0]-4)<0.0002
  globalback=root/('global-back'+str(index));run('experimental-decompile',globalwalk/'model.mdl',globalwalk/'model.vvd',globalwalk/'model.dx90.vtx',globalback)
  globalagain=root/('global-again'+str(index));run('experimental-build',globalback/'model.qc',globalagain)
  rebuiltdata=(globalagain/'model.mdl').read_bytes();ra=struct.unpack_from('<I',rebuiltdata,184)[0];rr=ra+struct.unpack_from('<I',rebuiltdata,ra+24)[0]
  assert data[row:row+44]==rebuiltdata[rr:rr+44]
  secondback=root/('global-second-back'+str(index));run('experimental-decompile',globalagain/'model.mdl',globalagain/'model.vvd',globalagain/'model.dx90.vtx',secondback)
  for left,right in zip(skeleton(globalback/'animation_0.smd'),skeleton(secondback/'animation_0.smd')):
   for leftpose,rightpose in zip(left,right):assert max(abs(x-y) for x,y in zip(leftpose,rightpose))<0.0002
  globalsdk=root/('global-sdk'+str(index));run('experimental-export-sdk2013',globalwalk/'model.mdl',globalwalk/'model.vvd',globalwalk/'model.dx90.vtx',globalsdk)
 for options in ('LM','LY motionrollback -1','LY motionrollback nan','predelta LY','toolchain_movement 1 128 -1 2 0 1 0 0 4 0'):
  (p/'model.qc').write_text(base+'$sequence bad walk.smd '+options+'\n');invalid=root/'invalid-global';run('experimental-build',p/'model.qc',invalid,ok=False);assert not invalid.exists()
 shifted=build('$sequence shifted walk.smd startloop 1 walkframe 2 LX LM\n','shifted-walk')
 shiftedback=root/'shifted-back';run('experimental-decompile',shifted/'model.mdl',shifted/'model.vvd',shifted/'model.dx90.vtx',shiftedback)
 for frame,value in zip(skeleton(shiftedback/'animation_0.smd'),(-1,0,-1)):assert abs(frame[0][1]-value)<0.0002
 shiftedagain=root/'shifted-again';run('experimental-build',shiftedback/'model.qc',shiftedagain)
 # Explicit walkframe leaves motiontype unset: forceAnimationLoop closes
 # all local channels after path extraction. Recovery retains baked samples.
 looping=build('$sequence walking walk.smd { loop\nwalkframe 2 LX LM\n}\n','walk-loop')
 loopback=root/'walk-loop-back';run('experimental-decompile',looping/'model.mdl',looping/'model.vvd',looping/'model.dx90.vtx',loopback)
 loopagain=root/'walk-loop-again';run('experimental-build',loopback/'model.qc',loopagain)
 ld=(looping/'model.mdl').read_bytes();la=struct.unpack_from('<I',ld,184)[0];lr=la+struct.unpack_from('<I',ld,la+24)[0]
 l2=(loopagain/'model.mdl').read_bytes();la2=struct.unpack_from('<I',l2,184)[0];lr2=la2+struct.unpack_from('<I',l2,la2+24)[0];assert ld[lr:lr+44]==l2[lr2:lr2+44]
 loopback2=root/'walk-loop-back2';run('experimental-decompile',loopagain/'model.mdl',loopagain/'model.vvd',loopagain/'model.dx90.vtx',loopback2)
 for left,right in zip(skeleton(loopback/'animation_0.smd'),skeleton(loopback2/'animation_0.smd')):
  for a,b in zip(left,right):assert max(abs(x-y) for x,y in zip(a,b))<0.0002
 # fixuploop(-1,1): half of endpoint discrepancy on each side.
 fixed=build('$sequence fixed motion.smd fixuploop -1 1\n','fixuploop')
 fb=root/'fixuploop-back';run('experimental-decompile',fixed/'model.mdl',fixed/'model.vvd',fixed/'model.dx90.vtx',fb)
 fixedvalues=skeleton(fb/'animation_0.smd')
 for i,sign in ((0,0.5),(2,-0.5)):
  for b,pose in enumerate(fixedvalues[i]):
   inverse=tuple(-v if c<3 else v for c,v in enumerate(quat(original[0][b])))
   correction=product(quat(original[2][b]),inverse)
   sinom=min(1,math.sqrt(sum(v*v for v in correction[:3])));sine=math.sin(math.asin(sinom)*sign)
   scaled=tuple(v*sine/(sinom+2**-23) for v in correction[:3])+(math.copysign(math.sqrt(max(0,1-sine*sine)),correction[3]),)
   expected=product(scaled,quat(original[i][b]));norm=math.sqrt(sum(v*v for v in expected));expected=tuple(v/norm for v in expected)
   assert abs(sum(a*b0 for a,b0 in zip(quat(pose),expected)))>1-1e-7
   for c in (1,2,3):assert abs(pose[c]-(original[i][b][c]+sign*(original[2][b][c]-original[0][b][c])))<0.0002
 # rotateto chooses yaw from root endpoint displacement, rotating both
 # root position and orientation without modifying descendants.
 turned=build('$sequence turned walk.smd rotateto 90\n','rotateto')
 tb=root/'rotateto-back';run('experimental-decompile',turned/'model.mdl',turned/'model.vvd',turned/'model.dx90.vtx',tb)
 for i,frame in enumerate(skeleton(tb/'animation_0.smd')):
  assert abs(frame[0][1])<0.0002 and abs(frame[0][2]-(0,1,4)[i])<0.0002
  assert abs(frame[0][6]-math.pi/2)<0.0002
  assert abs(frame[1][2]-1)<0.0002 and abs(frame[1][6])<0.0002
 aligned=build('$animation target match-reference.smd\n$sequence aligned motion.smd alignto target\n','alignto')
 ab=root/'alignto-back';run('experimental-decompile',aligned/'model.mdl',aligned/'model.vvd',aligned/'model.dx90.vtx',ab)
 for i,frame in enumerate(skeleton(ab/'animation_0.smd')):
  for b,pose in enumerate(frame):
   for c in (1,2,3):
    offset=original[2][0][c]-original[0][0][c] if b==0 and c in (1,2) else 0
    assert abs(pose[c]-original[i][b][c]-offset)<0.0002
   assert abs(sum(a*b0 for a,b0 in zip(quat(pose),quat(original[i][b]))))>1-1e-7
 selective=build('$animation target match-reference.smd\n$sequence aligned motion.smd align target X Z 1 2\n','align')
 sb=root/'align-back';run('experimental-decompile',selective/'model.mdl',selective/'model.vvd',selective/'model.dx90.vtx',sb)
 for i,frame in enumerate(skeleton(sb/'animation_0.smd')):
  for b,pose in enumerate(frame):
   for c in (1,2,3):
    offset=original[1][0][c]-original[2][0][c] if b==0 and c in (1,3) else 0
    assert abs(pose[c]-original[i][b][c]-offset)<0.0002
 # Selected child alignment uses world positions, not child local offsets.
 bonealigned=build('$animation target match-reference.smd\n$sequence aligned motion.smd alignbone child target X Y Z 0 0\n','alignbone')
 bab=root/'alignbone-back';run('experimental-decompile',bonealigned/'model.mdl',bonealigned/'model.vvd',bonealigned/'model.dx90.vtx',bab)
 def rotate_point(q,v):
  result=product(product(q,tuple(v)+(0,)),tuple(-x if j<3 else x for j,x in enumerate(q)))
  return result[:3]
 def child_world(frame):
  offset=rotate_point(quat(frame[0]),frame[1][1:4]);return tuple(frame[0][j+1]+offset[j] for j in range(3))
 source_world=child_world(original[2]);dest_world=child_world(original[0]);shift=tuple(a-b for a,b in zip(source_world,dest_world))
 for i,frame in enumerate(skeleton(bab/'animation_0.smd')):
  for c in (1,2,3):assert abs(frame[0][c]-original[i][0][c]-shift[c-1])<0.0002
 # Full rotation alignment follows inverse(dest*inverse(source)),
 # matching processAutoorigin rather than assuming source orientation.
 angular=build('$animation target match-reference.smd\n$sequence aligned motion.smd align target X Y Z XR YR ZR 0 0\n','align-angular')
 arb=root/'align-angular-back';run('experimental-decompile',angular/'model.mdl',angular/'model.vvd',angular/'model.dx90.vtx',arb)
 inv=lambda q:tuple(-v if j<3 else v for j,v in enumerate(q))
 correction=inv(product(quat(original[0][0]),inv(quat(original[2][0]))))
 pivot=rotate_point(correction,original[0][0][1:4]);shift=tuple(original[2][0][j+1]-pivot[j] for j in range(3))
 for i,frame in enumerate(skeleton(arb/'animation_0.smd')):
  expected=product(correction,quat(original[i][0]));assert abs(sum(a*b for a,b in zip(expected,quat(frame[0]))))>1-1e-7
  point=rotate_point(correction,original[i][0][1:4])
  for j in range(3):assert abs(frame[0][j+1]-point[j]-shift[j])<0.0002
 for index,name in enumerate(('XR','YR','ZR','LXR','LYR','LZR')):
  axis=index%3
  angular=build('$animation target match-reference.smd\n$sequence aligned motion.smd align target '+name+' 0 0\n','align-axis'+str(index))
  dest=root/('align-axis-back'+str(index));run('experimental-decompile',angular/'model.mdl',angular/'model.vvd',angular/'model.dx90.vtx',dest)
  difference=product(quat(original[0][0]),inv(quat(original[2][0])));selected=[0,0,0,difference[3]];selected[axis]=difference[axis];length=math.sqrt(sum(v*v for v in selected));correction=inv(tuple(v/length for v in selected))
  for i,frame in enumerate(skeleton(dest/'animation_0.smd')):
   expected=product(correction,quat(original[i][0]));assert abs(sum(a*b for a,b in zip(expected,quat(frame[0]))))>1-1e-7
   point=rotate_point(correction,original[i][0][1:4])
   for j in range(3):assert abs(frame[0][j+1]-point[j])<0.0002
 # Baked alignment must survive QC recovery and SDK conversion.
 angularsdk=root/'angular-sdk';run('experimental-export-sdk2013',angular/'model.mdl',angular/'model.vvd',angular/'model.dx90.vtx',angularsdk)
 again=root/'angular-again';run('experimental-build',arb/'model.qc',again)
 againback=root/'angular-again-back';run('experimental-decompile',again/'model.mdl',again/'model.vvd',again/'model.dx90.vtx',againback)
 for left,right in zip(skeleton(arb/'animation_0.smd'),skeleton(againback/'animation_0.smd')):
  for a,b in zip(left,right):assert max(abs(x-y) for x,y in zip(a,b))<0.0002
 counter=build('$sequence counter motion.smd counterrotateto 20 30 40 child\n','counterrotate')
 cb=root/'counterrotate-back';run('experimental-decompile',counter/'model.mdl',counter/'model.vvd',counter/'model.dx90.vtx',cb)
 target=product(quat([1,0,0,0,0,0,-math.pi/2]),quat([1,0,0,0,math.radians(40),math.radians(20),math.radians(30)]))
 for i,frame in enumerate(skeleton(cb/'animation_0.smd')):
  world=product(quat(frame[0]),quat(frame[1]));assert abs(sum(a*b for a,b in zip(world,target)))>1-1e-7
  for b in range(2):
   for j in (1,2,3):assert abs(frame[b][j]-original[i][b][j])<0.0002
 # Decode generated RLE directly in engine coordinates, independently of QC recovery.
 binary=(counter/'model.mdl').read_bytes();bonebase=struct.unpack_from('<I',binary,160)[0];descriptor=struct.unpack_from('<I',binary,184)[0];owner=descriptor+struct.unpack_from('<I',binary,descriptor+56)[0];engineposes=[]
 for bone in range(2):
  record,flags,nextoffset=struct.unpack_from('<BBh',binary,owner);assert record==bone and flags==12
  angles=[]
  for axis in range(3):
   table=owner+4;offset=struct.unpack_from('<h',binary,table+axis*2)[0];valid,total=struct.unpack_from('<BB',binary,table+offset);assert valid>0 and total>0
   quantized=struct.unpack_from('<h',binary,table+offset+2)[0]
   baseangle=struct.unpack_from('<f',binary,bonebase+bone*216+60+axis*4)[0];scale=struct.unpack_from('<f',binary,bonebase+bone*216+84+axis*4)[0];angles.append(baseangle+quantized*scale)
  engineposes.append(quat([bone,0,0,0,*angles]));owner+=nextoffset
 engineworld=product(*engineposes);requested=quat([1,0,0,0,math.radians(40),math.radians(20),math.radians(30)])
 assert abs(sum(a*b for a,b in zip(engineworld,requested)))>1-1e-7
 counteragain=root/'counter-again';run('experimental-build',cb/'model.qc',counteragain)
 counterback=root/'counter-again-back';run('experimental-decompile',counteragain/'model.mdl',counteragain/'model.vvd',counteragain/'model.dx90.vtx',counterback)
 for frame in skeleton(counterback/'animation_0.smd'):
  world=product(quat(frame[0]),quat(frame[1]));assert abs(sum(a*b for a,b in zip(world,target)))>1-1e-7
 blended=build('$animation target match-reference.smd\n$sequence blended motion.smd matchblend target 0 1 -1 0\n','matchblend')
 bb=root/'matchblend-back';run('experimental-decompile',blended/'model.mdl',blended/'model.vvd',blended/'model.dx90.vtx',bb)
 for i,frame in enumerate(skeleton(bb/'animation_0.smd')):
  strength=(0.5,1,0)[i]
  for b,pose in enumerate(frame):
   correction=product(quat(original[2][b]),inv(quat(original[1][b])))
   sinom=min(1,math.sqrt(sum(v*v for v in correction[:3])));sine=math.sin(math.asin(sinom)*strength)
   scaled=tuple(v*sine/(sinom+2**-23) for v in correction[:3])+(math.copysign(math.sqrt(max(0,1-sine*sine)),correction[3]),)
   expected=product(scaled,quat(original[i][b]));norm=math.sqrt(sum(v*v for v in expected));expected=tuple(v/norm for v in expected)
   assert abs(sum(a*b0 for a,b0 in zip(quat(pose),expected)))>1-1e-7
   for c in (1,2,3):assert abs(pose[c]-original[i][b][c]-strength*(original[2][b][c]-original[1][b][c]))<0.0002
 blendagain=root/'blend-again';run('experimental-build',bb/'model.qc',blendagain)
 blendback=root/'blend-again-back';run('experimental-decompile',blendagain/'model.mdl',blendagain/'model.vvd',blendagain/'model.dx90.vtx',blendback)
 for left,right in zip(skeleton(bb/'animation_0.smd'),skeleton(blendback/'animation_0.smd')):
  for a,b in zip(left,right):assert max(abs(x-y) for x,y in zip(a,b))<0.0002
 blendsdk=root/'blend-sdk';run('experimental-export-sdk2013',blended/'model.mdl',blended/'model.vvd',blended/'model.dx90.vtx',blendsdk)
 loopblend=build('$animation target match-reference.smd\n$sequence blended motion.smd loop matchblend target 0 0 -1 1\n','matchblend-loop')
 lb=root/'matchblend-loop-back';run('experimental-decompile',loopblend/'model.mdl',loopblend/'model.vvd',loopblend/'model.dx90.vtx',lb)
 loopframes=skeleton(lb/'animation_0.smd')
 for a,b in zip(loopframes[0],loopframes[-1]):assert max(abs(x-y) for x,y in zip(a,b))<0.0002
 weightedblend=build('$weightlist mask { root 0 child 0.25 }\n$animation target match-reference.smd\n$sequence blended motion.smd weightlist mask matchblend target 0 1 -1 0\n','matchblend-weight')
 wb=root/'matchblend-weight-back';run('experimental-decompile',weightedblend/'model.mdl',weightedblend/'model.vvd',weightedblend/'model.dx90.vtx',wb)
 weightedframes=skeleton(wb/'animation_0.smd');fullframes=skeleton(bb/'animation_0.smd')
 for i,frame in enumerate(weightedframes):
  assert max(abs(a-b) for a,b in zip(frame[0],original[i][0]))<0.0002
  assert max(abs(a-b) for a,b in zip(frame[1],fullframes[i][1]))<0.0002
 worldblend=build('$weightlist mask { root 0.25 posweight 0.5 child 0.75 posweight 0.25 }\n$animation target match-reference.smd\n$sequence blended motion.smd weightlist mask worldspaceblend target\n','worldblend')
 worldback=root/'worldblend-back';run('experimental-decompile',worldblend/'model.mdl',worldblend/'model.vvd',worldblend/'model.dx90.vtx',worldback)
 def slerp(a,b,t):
  dot=sum(x*y for x,y in zip(a,b))
  if dot<0:b=tuple(-v for v in b);dot=-dot
  if 1-dot<=0.000001:result=tuple((1-t)*x+t*y for x,y in zip(a,b));length=math.sqrt(sum(v*v for v in result));return tuple(v/length for v in result)
  angle=math.acos(min(1,dot));return tuple((math.sin((1-t)*angle)*x+math.sin(t*angle)*y)/math.sin(angle) for x,y in zip(a,b))
 for i,frame in enumerate(skeleton(worldback/'animation_0.smd')):
  for b in range(2):
   before=quat(original[i][0]) if b==0 else product(quat(original[i][0]),quat(original[i][1]))
   targetworld=quat(original[2][0]) if b==0 else product(quat(original[2][0]),quat(original[2][1]))
   expected=slerp(before,targetworld,(0.25,0.75)[b]);actual=quat(frame[0]) if b==0 else product(quat(frame[0]),quat(frame[1]))
   assert abs(sum(a*b0 for a,b0 in zip(expected,actual)))>1-1e-7
   for c in (1,2,3):assert abs(frame[b][c]-original[i][b][c]-(0 if b==0 else 0.25*(original[2][b][c]-original[i][b][c])))<0.0002
 worldagain=root/'world-again';run('experimental-build',worldback/'model.qc',worldagain)
 worldsdk=root/'world-sdk';run('experimental-export-sdk2013',worldblend/'model.mdl',worldblend/'model.vvd',worldblend/'model.dx90.vtx',worldsdk)
 for phase in (0,1,7):
  loopworld=build('$animation target match-reference.smd\n$sequence blended motion.smd numframes 4 worldspaceblendloop target '+str(phase)+'\n','worldloop'+str(phase))
  loopback=root/('worldloop-back'+str(phase));run('experimental-decompile',loopworld/'model.mdl',loopworld/'model.vvd',loopworld/'model.dx90.vtx',loopback)
  # Source period is two: target frame zero is original frame two.
  for i,frame in enumerate(skeleton(loopback/'animation_0.smd')):
   sample=i*2/3+phase;first=int(sample)%2;t=sample-int(sample)
   samples=(original[2],original[1]);expectedlocal=[slerp(quat(samples[first][b]),quat(samples[(first+1)%2][b]),t) for b in range(2)]
   for b in range(2):assert abs(sum(a*b0 for a,b0 in zip(quat(frame[b]),expectedlocal[b])))>1-1e-7
   for c in (1,2,3):assert abs(frame[1][c]-((1-t)*samples[first][1][c]+t*samples[(first+1)%2][1][c]))<0.0002
 loopagain=root/'worldloop-again';run('experimental-build',loopback/'model.qc',loopagain)
 loopagainback=root/'worldloop-again-back';run('experimental-decompile',loopagain/'model.mdl',loopagain/'model.vvd',loopagain/'model.dx90.vtx',loopagainback)
 for left,right in zip(skeleton(loopback/'animation_0.smd'),skeleton(loopagainback/'animation_0.smd')):
  for a,b in zip(left,right):assert max(abs(x-y) for x,y in zip(a,b))<0.0002
 loopsdk=root/'worldloop-sdk';run('experimental-export-sdk2013',loopworld/'model.mdl',loopworld/'model.vvd',loopworld/'model.dx90.vtx',loopsdk)
 for index,option in enumerate(('worldspaceblend relative','worldspaceblendloop relative 0','align relative X 0 0','matchblend relative 0 0 -1 1')):
  (p/'model.qc').write_text(base+'$animation relative motion.smd lineardelta\n$sequence invalid motion.smd '+option+'\n');invalid=root/('relative-reference'+str(index));run('experimental-build',p/'model.qc',invalid,ok=False);assert not invalid.exists()
 defaultcounter=build('$sequence counter motion.smd counterrotate child\n','defaultcounter')
 defaultback=root/'defaultcounter-back';run('experimental-decompile',defaultcounter/'model.mdl',defaultcounter/'model.vvd',defaultcounter/'model.dx90.vtx',defaultback)
 defaulttarget=quat([1,0,0,0,0,0,math.pi/2])
 for frame in skeleton(defaultback/'animation_0.smd'):
  world=product(quat(frame[0]),quat(frame[1]));assert abs(sum(a*b for a,b in zip(world,defaulttarget)))>1-1e-7
 for index,axis in enumerate(('x','y','z','-x','-y','-z')):
  altered=build('$upaxis '+axis+'\n$sequence counter motion.smd counterrotate child\n','defaultaxis'+str(index))
  alteredback=root/('defaultaxis-back'+str(index));run('experimental-decompile',altered/'model.mdl',altered/'model.vvd',altered/'model.dx90.vtx',alteredback)
  motionframes=skeleton(alteredback/'animation_0.smd')
  declaration={'x':(0,math.pi/2,math.pi/2),'y':(math.pi/2,0,math.pi/2),'z':(0,0,math.pi/2),'-x':(0,-math.pi/2,math.pi/2),'-y':(-math.pi/2,0,math.pi/2),'-z':(0,0,math.pi/2)}[axis]
  expectedworld=quat([1,0,0,0,*declaration])
  for frame in motionframes:
   world=product(quat(frame[0]),quat(frame[1]));assert abs(sum(a*b for a,b in zip(world,expectedworld)))>1-1e-7
 defaultagain=root/'defaultcounter-again';run('experimental-build',defaultback/'model.qc',defaultagain)
 defaultsdk=root/'defaultcounter-sdk';run('experimental-export-sdk2013',defaultcounter/'model.mdl',defaultcounter/'model.vvd',defaultcounter/'model.dx90.vtx',defaultsdk)
 originalbind=(p/'reference.smd').read_text()
 (p/'reference.smd').write_text(originalbind.replace('0 0 0 0 0 0 0\n1 0 1 0 0 0 0','0 0 0 0 0.1 0.2 -0.3\n1 0 1 0 0.2 -0.1 0.4'))
 nonzerobind=build('$sequence counter motion.smd counterrotate child\n','nonzero-bind-counter')
 nonzeroback=root/'nonzero-bind-back';run('experimental-decompile',nonzerobind/'model.mdl',nonzerobind/'model.vvd',nonzerobind/'model.dx90.vtx',nonzeroback)
 expectedworld=product(defaulttarget,product(quat(original[0][0]),quat(original[0][1])))
 for frame in skeleton(nonzeroback/'animation_0.smd'):
  world=product(quat(frame[0]),quat(frame[1]));assert abs(sum(a*b for a,b in zip(world,expectedworld)))>1-1e-7
 (p/'reference.smd').write_text(originalbind)
 # Corruptions must reject before any directory is published.
 for i,(at,value) in enumerate([(s+12,0x80000000),(s+24,1024),(e+8,1),(e,0x7fc00000),(e+76,1),(s+104,0xbf800000)]):
  bad=bytearray(d);struct.pack_into('<I',bad,at,value);mdl=root/f'bad{i}.mdl';mdl.write_bytes(bad)
  target=root/f'badout{i}';run('experimental-decompile',mdl,out/'model.vvd',out/'model.dx90.vtx',target,ok=False);assert not target.exists()
 for i,options in enumerate(['predelta X','counterrotate missing','predelta counterrotate child','counterrotateto nan 0 0 child','counterrotateto 0 0 0 missing','predelta counterrotateto 0 0 0 child','worldspaceblendloop target -1','worldspaceblendloop missing 0','numframes 1 worldspaceblendloop target 0','worldspaceblend missing','predelta worldspaceblend target','predelta matchblend target 0 0 -1 1','matchblend missing 0 0 -1 1','matchblend target 0 0 1 1','matchblend target 0 999 -1 1','alignto missing','alignbone missing target X 0 0','align target X 999 0','align target X 0 999','align target X -1 0','fixuploop 1 2','fixuploop 0 0','rotateto nan','rotateto 360001','compress 0','numframes 5001','startloop 3','fadein -1','activity ACT_BAD 0','event 2 3 "bad"','event 2 -1 "bad"','event 2 0 "'+('x'*64)+'"','event 99999999999999 0 ""','event NAME 0 "bad\\name"','match missing','match','subtract missing 0','presubtract missing 0','weightlist missing','derivative nan','lineardelta numframes 5001']):
  (p/'model.qc').write_text(base+'$sequence bad motion.smd { '+options+'\n}\n');target=root/f'invalid{i}'
  run('experimental-build',p/'model.qc',target,ok=False);assert not target.exists()
 for i,text in enumerate(['$weightlist bad { root -1 }\n','$weightlist bad { root 1.1 }\n','$weightlist bad { posweight 1 }\n','$weightlist bad { root 0 posweight 1 }\n','$weightlist bad { missing 1 }\n','$weightlist bad { root 1\n']):
  (p/'model.qc').write_text(base+text+'$sequence bad motion.smd\n');target=root/f'badweight{i}'
  run('experimental-build',p/'model.qc',target,ok=False);assert not target.exists()
 print('ordered animation commands, shared references, loop closure, metadata, SDK and malformed input passed')
