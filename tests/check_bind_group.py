"""MDL-driven association of generated bind files, fixed local profile, no poses."""
import pathlib
import struct
import subprocess
import sys
import tempfile


def check(mdl, vvd, vtx):
    def need(ok):
        if not ok:
            raise ValueError('bind group differs')
    def r(d, fmt, at):
        need(0 <= at <= len(d)-struct.calcsize(fmt))
        return struct.unpack_from(fmt, d, at)
    def span(d, at, count, stride):
        need(0 <= count <= 1000000 and 0 <= at <= len(d)-count*stride)
    need(r(mdl, '<2I', 0) == (0x54534449, 49))
    need(r(mdl, '<I', 76)[0] == len(mdl))
    checksum = r(mdl, '<I', 8)[0]
    h = r(vvd, '<16I', 0)
    f = r(vtx, '<iiHH6I', 0)
    need(h[:4] == (0x56534449, 4, checksum, 1) and h[12] == 0)
    need(f[0] == 7 and f[5] == checksum and f[6] == 1)
    need(0 < h[4] <= 1000000 and h[4:12] == (h[4],)*8)
    need(h[13] == 0 and h[14] == 64 and h[15] == 64+h[4]*48)
    span(vvd,h[14],h[4],48); span(vvd,h[15],h[4],16)
    bones, bonebase = r(mdl, '<2I', 156)
    need(0 < bones <= 128)
    span(mdl,bonebase,bones,216)
    bodies, body = r(mdl, '<2I', 232)
    need(0 < bodies <= 128 and f[8] == bodies)
    span(mdl,body,bodies,16); span(vtx,f[9],bodies,8)
    total = 0
    for b in range(bodies):
        owner = body+b*16
        need(r(mdl, '<I', owner+4) == (1,))
        model = owner+r(mdl, '<i', owner+12)[0]
        nm, mo, nv, vb, tb = r(mdl, '<5I', model+72)
        need(0 < nm <= 32768 and nv < 65536 and vb == total*48 and tb == total*16)
        span(mdl,model,1,156); span(mdl,model+mo,nm,116)
        ob = f[9]+b*8
        n, off = r(vtx, '<2i', ob); need(n == 1)
        om = ob+off
        n, off = r(vtx, '<2i', om); need(n == 1)
        lod = om+off
        n, off = r(vtx, '<2i', lod); need(n == nm)
        meshbase = lod+off
        span(vtx,meshbase,nm,9)
        covered = 0
        for m in range(nm):
            mesh = model+mo+m*116
            material, back, count, first = r(mdl, '<4i', mesh)
            need(mesh+back == model and first == covered and 0 <= count <= nv-covered)
            refs, families, skin = r(mdl, '<3I', 220)
            nt = r(mdl, '<I', 204)[0]
            need(families == 1 and 0 <= material < refs and r(mdl, '<H', skin+material*2)[0] < nt)
            optimized = meshbase+m*9
            ng, off, flags = r(vtx, '<2iB', optimized)
            need(flags == 0x80 and 0 < ng <= 100000)
            span(vtx,optimized+off,ng,33)
            for g in range(ng):
                group = optimized+off+g*33
                nvert, vo, ni, io, ns, so, gf, top, to = r(vtx, '<6iB2i', group)
                need(gf == 0x82 and top == to == 0 and 0 < ns <= 100000)
                need(0 <= nvert <= 65536 and 0 <= ni <= 1000000)
                span(vtx,group+vo,nvert,9); span(vtx,group+io,ni,2)
                span(vtx,group+so,ns,35)
                palette = {}
                for s in range(ns):
                    strip = group+so+s*35
                    n, start, vc, fv, blend, sf, changes, bo, top, to = r(vtx, '<4ihB4i', strip)
                    need(sf == 1 and top == to == 0 and n % 3 == 0 and 0 <= start <= ni and 0 <= n <= ni-start)
                    need(0 <= fv <= nvert and 0 <= vc <= nvert-fv and 0 <= changes <= 128)
                    span(vtx,strip+bo,changes,8)
                    need(1 <= blend <= 3)
                    for k in range(changes):
                        slot, bone = r(vtx, '<2i', strip+bo+k*8)
                        need(0 <= slot < 128 and 0 <= bone < bones)
                        palette[slot] = bone
                    for k in range(start,start+n):
                        index = r(vtx, '<H', group+io+k*2)[0]
                        need(fv <= index < fv+vc)
                        weights, nw, original, slots = r(vtx, '<3sBH3s', group+vo+index*9)
                        need(original < count and 1 <= nw <= 3)
                        vertex = r(vvd, '<3f3BB', h[14]+vb+(first+original)*48)
                        need(vertex[6] == nw)
                        for w in range(nw):
                            need(weights[w] < nw and slots[w] in palette)
                            need(palette[slots[w]] == vertex[3+weights[w]])
            covered += count
        need(covered == nv)
        total += nv
    need(total == h[4] and h[15]+total*16 == len(vvd))


with tempfile.TemporaryDirectory() as tmp:
    paths = [pathlib.Path(tmp)/('model'+s) for s in ('.mdl','.vvd','.vtx')]
    subprocess.run([sys.argv[1],sys.argv[2],*map(str,paths)],check=True)
    data = [p.read_bytes() for p in paths]
    check(*data)
    body = struct.unpack_from('<I',data[0],236)[0]+16
    model = body+struct.unpack_from('<i',data[0],body+12)[0]
    tx = data[2]
    ob = struct.unpack_from('<I',tx,32)[0]
    om = ob+struct.unpack_from('<i',tx,ob+4)[0]
    lod = om+struct.unpack_from('<i',tx,om+4)[0]
    optimized = lod+struct.unpack_from('<i',tx,lod+4)[0]
    group = optimized+struct.unpack_from('<i',tx,optimized+4)[0]
    strip = group+struct.unpack_from('<i',tx,group+20)[0]
    for file, offset in ((0,8),(1,8),(2,16),(0,model+84),(0,model+88),(0,model+76),(1,56),(1,60),(0,156),
                         (2,group+4),(2,group+12),(2,group+20),(2,strip+23)):
        bad = list(data); changed = bytearray(bad[file])
        struct.pack_into('<I',changed,offset,0x7fffffff); bad[file] = changed
        try:
            check(*bad)
        except ValueError:
            continue
        raise AssertionError('corruption accepted')
