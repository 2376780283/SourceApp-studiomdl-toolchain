"""Independent full RLE frame walk of generated 300-frame rotated fixture."""
import pathlib
import struct
import subprocess
import sys
import tempfile
import math


def check(d):
    def need(ok):
        if not ok:
            raise ValueError('animated fixture differs')
    def r(fmt,at):
        need(0 <= at <= len(d)-struct.calcsize(fmt))
        return struct.unpack_from(fmt,d,at)
    need(r('<I',76)[0] == len(d))
    count, animations, sequences, seq = r('<4I',180)
    need(count == sequences == 1)
    need(r('<i',animations)[0]+animations == 0)
    need(r('<f2I',animations+8) == (30.0,0,300))
    block, index = r('<2I',animations+52); need(block == 0 and index > 0)
    need(seq+r('<i',seq)[0] == 0)
    need(r('<H',seq+r('<i',seq+60)[0])[0] == 0)
    need(r('<f',seq+132)[0] == 299.0)
    low, high = r('<3f',seq+32), r('<3f',seq+44)
    need(all(math.isfinite(v) for v in (*low,*high)))
    need(all(a <= b for a,b in zip(low,high)) and high[1] > 2.9)
    bones, bonebase = r('<2I',156); need(bones == 2)
    owner = animations+index
    for b in range(bones):
        bone, flags, nextoffset = r('<BBh',owner); need(bone == b and flags == 12)
        end = owner+nextoffset if nextoffset else len(d)
        need(owner+16 <= end <= len(d))
        scales = r('<6f',bonebase+b*216+72)
        for c in range(6):
            table = owner+4+(6 if c < 3 else 0)
            offset = r('<h',table+(c%3)*2)[0]; need(offset >= 6)
            at = table+offset; f = 0
            while f < 300:
                valid,total = r('<BB',at)
                need(0 < valid <= total and f+total <= 300 and at+2+valid*2 <= end)
                values = r('<'+'h'*valid,at+2)
                for k in range(total):
                    # Z90 root motion turns original +X into +Y.
                    expected = (f+k)*0.01 if (b,c)==(0,1) else ((f+k)*0.002 if (b,c)==(1,5) else 0)
                    value = values[min(k,valid-1)]*scales[c]
                    need(math.isfinite(value) and abs(value-expected) <= scales[c]*0.501+1e-6)
                f += total; at += 2+valid*2
        if b+1 < bones:
            need(nextoffset > 0); owner += nextoffset
        else:
            need(nextoffset == 0)


with tempfile.TemporaryDirectory() as tmp:
    path = pathlib.Path(tmp)/'animated.mdl'
    subprocess.run([sys.argv[1],sys.argv[2],str(path)],check=True)
    data = path.read_bytes(); check(data)
    animation = struct.unpack_from('<I',data,184)[0]
    owner = animation+struct.unpack_from('<I',data,animation+56)[0]
    for offset,fmt,value in ((animation+16,'<I',299),(owner+2,'<h',1),(owner+4,'<h',-1)):
        bad=bytearray(data);struct.pack_into(fmt,bad,offset,value)
        try:
            check(bad)
        except ValueError:
            continue
        raise AssertionError('corruption accepted')
