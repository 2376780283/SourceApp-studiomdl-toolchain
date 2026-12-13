"""Independent QC matrix oracle; synthetic numerical evidence, not engine qualification."""
import math
import pathlib
import struct
import subprocess
import sys
import tempfile

exe=sys.argv[1]
def mul(a,b):
    return [[sum(a[i][k]*b[k][j] for k in range(3)) for j in range(3)] for i in range(3)]
def rotation(x,y,z):
    cx,sx,cy,sy,cz,sz=math.cos(x),math.sin(x),math.cos(y),math.sin(y),math.cos(z),math.sin(z)
    return mul([[cz,-sz,0],[sz,cz,0],[0,0,1]],mul([[cy,0,sy],[0,1,0],[-sy,0,cy]],[[1,0,0],[0,cx,-sx],[0,sx,cx]]))
def vector(m,v):
    return [sum(a*b for a,b in zip(row,v)) for row in m]
def close(a,b,tolerance=2e-5):
    assert len(a)==len(b) and all(abs(x-y)<tolerance for x,y in zip(a,b)),(a,b)
def run(*args,ok=True):
    result=subprocess.run([exe,*map(str,args)],capture_output=True,text=True)
    assert (result.returncode==0)==ok,result.stderr
    return result

with tempfile.TemporaryDirectory() as tmp:
    root=pathlib.Path(tmp)
    positions=[(1,2,3),(4,2,3),(1,5,3)]
    normal=(0,0,1)
    roots=[(2,-1,3),(-3,2,1)]
    angles=[(.2,-.3,.4),(-.4,.1,-.2)]
    def smd(animated=False):
        text='version 1\nnodes\n0 "root_a" -1\n1 "root_b" -1\nend\nskeleton\n'
        for t in range(2 if animated else 1):
            text+=f'time {t}\n'
            for b,(p,r) in enumerate(zip(roots,angles)):
                text+=f'{b} '+ ' '.join(map(str,[p[0]+t,p[1],p[2],*r]))+'\n'
        text+='end\n'
        if not animated:
            text+='triangles\nmaterial\n'
            for i,p in enumerate(positions):
                text+=f'{i%2} '+ ' '.join(map(str,[*p,*normal,i/2,i/2]))+'\n'
            text+='end\n'
        return text
    (root/'mesh.smd').write_text(smd())
    (root/'anim.smd').write_text(smd(True))
    half=math.pi/2
    axes={'x':(0,half),'-x':(0,-half),'y':(half,0),'-y':(-half,0),'z':(0,0),'-z':(0,0)}
    cases=[(axis,rx,ry,yaw) for axis,(rx,ry) in axes.items() for yaw in (0,27,-63)]
    for case,(axis,rx,ry,yaw) in enumerate(cases):
        # Axis resets prior yaw; origin with no yaw retains the current rotation.
        prefix=f'$origin 9 8 7 11\n$upaxis {axis}\n$origin 1 2 3 {yaw}\n$scale 2\n'
        # Animation loaded first, different geometry source, two independent roots.
        qc=prefix+'$modelname coordinates.mdl\n$sequence idle anim.smd fps 30\n$body mesh mesh.smd\n$maxeyedeflection 37\n'
        (root/'model.qc').write_text(qc)
        out=root/f'out-{case}'
        run('experimental-build',root/'model.qc',out)
        matrix=rotation(rx,ry,(yaw+90)*math.pi/180)
        vvd=(out/'model.vvd').read_bytes();start=struct.unpack_from('<I',vvd,56)[0]
        assert struct.unpack_from('<I',vvd,16)[0]==3
        for i,p in enumerate(positions):
            close(struct.unpack_from('<3f',vvd,start+i*48+16),vector(matrix,[2*v-o for v,o in zip(p,(1,2,3))]))
            close(struct.unpack_from('<3f',vvd,start+i*48+28),vector(matrix,normal))
        mdl=(out/'model.mdl').read_bytes();bones=struct.unpack_from('<I',mdl,160)[0]
        hdr2=struct.unpack_from('<I',mdl,400)[0]
        close([struct.unpack_from('<f',mdl,hdr2+12)[0]],[math.cos(math.radians(37))],1e-7)
        for b,(p,r) in enumerate(zip(roots,angles)):
            at=bones+b*216
            close(struct.unpack_from('<3f',mdl,at+32),vector(matrix,[2*v-o for v,o in zip(p,(1,2,3))]))
            actual=rotation(*struct.unpack_from('<3f',mdl,at+60));expected=mul(matrix,rotation(*r))
            close(sum(actual,[]),sum(expected,[]))
            # poseToBone must invert the independently calculated global bind.
            inverse=struct.unpack_from('<12f',mdl,at+96)
            transpose=list(map(list,zip(*expected)))
            translation=vector(matrix,[2*v-o for v,o in zip(p,(1,2,3))])
            for row in range(3):
                close(inverse[row*4:row*4+3],transpose[row])
                close([inverse[row*4+3]],[-sum(a*b for a,b in zip(transpose[row],translation))])
        project=root/f'project-{case}'
        run('experimental-decompile',out/'model.mdl',out/'model.vvd',out/'model.dx90.vtx',project)
        # Export reverses the standard Z rotation once. Compare sampled animation
        # in that documented art space using independently calculated matrices.
        text=(project/'animation_0.smd').read_text().split('skeleton\n',1)[1].split('end',1)[0]
        undo=rotation(0,0,-half);art=mul(undo,matrix);frame=0
        for line in text.splitlines():
            parts=line.split()
            if not parts:continue
            if parts[0]=='time':frame=int(parts[1]);continue
            b=int(parts[0]);values=list(map(float,parts[1:]));p=roots[b];r=angles[b]
            close(values[:3],vector(art,[2*(p[0]+frame)-1,2*p[1]-2,2*p[2]-3]))
            close(sum(rotation(*values[3:]),[]),sum(mul(art,rotation(*r)),[]),1e-4)
        rebuilt=root/f'rebuilt-{case}'
        run('experimental-build',project/'model.qc',rebuilt)
        rebuilt_mdl=(rebuilt/'model.mdl').read_bytes();h=struct.unpack_from('<I',rebuilt_mdl,400)[0]
        assert rebuilt_mdl[h+12:h+16]==mdl[hdr2+12:hdr2+16]
    for command in ('$hierarchy root_b root_a','$heirarchy root_b root_a','$insertbone root_b ignored root_a'):
        (root/'model.qc').write_text('$modelname hierarchy.mdl\n$body mesh mesh.smd\n$sequence idle anim.smd\n'+command+'\n')
        target=root/f'hierarchy-{command.split()[0][1:]}'
        run('experimental-build',root/'model.qc',target)
        data=(target/'model.mdl').read_bytes();base=struct.unpack_from('<I',data,160)[0]
        assert struct.unpack_from('<i',data,base+216+4)[0]==0
        hierarchy_vvd=(target/'model.vvd').read_bytes();vertex_start=struct.unpack_from('<I',hierarchy_vvd,56)[0]
        for i,(x,y,z) in enumerate(positions):
            close(struct.unpack_from('<3f',hierarchy_vvd,vertex_start+i*48+16),(-y,x,z))
            assert hierarchy_vvd[vertex_start+i*48+12]==i%2
            close([struct.unpack_from('<f',hierarchy_vvd,vertex_start+i*48)[0]],[1])
        # Forced parent changes local poses while preserving world bind matrices.
        matrices=[]
        for b in range(2):
            at=base+b*216;local=rotation(*struct.unpack_from('<3f',data,at+60))
            translation=list(struct.unpack_from('<3f',data,at+32))
            if b:
                parent,pt=matrices[0];local=mul(parent,local);translation=[a+b for a,b in zip(vector(parent,translation),pt)]
            matrices.append((local,translation))
            expected=mul(rotation(0,0,half),rotation(*angles[b]))
            close(sum(local,[]),sum(expected,[]))
            close(translation,vector(rotation(0,0,half),roots[b]))
        hierarchy_project=root/(target.name+'-project')
        run('experimental-decompile',target/'model.mdl',target/'model.vvd',target/'model.dx90.vtx',hierarchy_project)
        run('experimental-build',hierarchy_project/'model.qc',root/(target.name+'-rebuilt'))
        animation=(hierarchy_project/'animation_0.smd').read_text().split('skeleton\n')[1].split('end')[0]
        poses={};frame=0
        for line in animation.splitlines():
            fields=line.split()
            if not fields:continue
            if fields[0]=='time':frame=int(fields[1]);poses={};continue
            b=int(fields[0]);values=list(map(float,fields[1:]));local=rotation(*values[3:]);translation=values[:3]
            if b:
                parent,pt=poses[0];local=mul(parent,local);translation=[a+b for a,b in zip(vector(parent,translation),pt)]
            poses[b]=(local,translation)
            close(sum(local,[]),sum(rotation(*angles[b]),[]),1e-4)
            close(translation,[roots[b][0]+frame,roots[b][1],roots[b][2]],1e-4)
    for rule in ('$hierarchy root_b unknown','$hierarchy root_a root_b\n$hierarchy root_b root_a','$hierarchy root_a root_a'):
        (root/'model.qc').write_text('$modelname invalid.mdl\n$body mesh mesh.smd\n$sequence idle anim.smd\n'+rule+'\n')
        target=root/('bad-rule-'+str(len(rule)))
        run('experimental-build',root/'model.qc',target,ok=False);assert not target.exists()
    # First load wins for scale even when the first reference is animation.
    (root/'combined.smd').write_text(smd())
    (root/'model.qc').write_text('$modelname cached.mdl\n$scale 3\n$sequence idle combined.smd\n$scale 7\n$body mesh combined.smd\n')
    cached=root/'cached';run('experimental-build',root/'model.qc',cached)
    cached_vvd=(cached/'model.vvd').read_bytes();start=struct.unpack_from('<I',cached_vvd,56)[0]
    for i,(x,y,z) in enumerate(positions):
        close(struct.unpack_from('<3f',cached_vvd,start+i*48+16),(-3*y,3*x,3*z))
    # A scalar-only hdr2 must not become an escape hatch for unsupported tables.
    original_mdl=(out/'model.mdl').read_bytes()
    for field,bits in ((0,1),(8,1),(16,4),(12,0x7fc00000),(12,0x40000000)):
        damaged=bytearray(original_mdl);struct.pack_into('<I',damaged,hdr2+field,bits)
        badmdl=root/f'hdr2-{field}-{bits}.mdl';badmdl.write_bytes(damaged)
        target=root/f'hdr2-reject-{field}-{bits}'
        run('experimental-decompile',badmdl,out/'model.vvd',out/'model.dx90.vtx',target,ok=False)
        assert not target.exists()
    for value in ('-1','181','nan'):
        (root/'model.qc').write_text(qc+f'$maxeyedeflection {value}\n')
        bad=root/('bad-'+value);run('experimental-build',root/'model.qc',bad,ok=False);assert not bad.exists()
print('QC coordinate matrices, normals, multi-root binds, inverse binds, animation and hdr2 passed')
