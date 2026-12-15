import sys, math, struct
from pathlib import Path
out=Path(sys.argv[1])
def read(name):
    with (out/(name+'.pfm')).open('rb') as f:
        assert f.readline()==b'PF\n'
        w,h=map(int,f.readline().split())
        scale=float(f.readline())
        assert abs(scale)==1 and (w,h)==(160,96)
        values=struct.unpack(('<' if scale<0 else '>')+str(w*h*3)+'f',f.read())
        assert all(map(math.isfinite,values)) and max(values)>0
        print(name,'peak',max(values),'mean',sum(values)/len(values))
        return values
assert read('master')!=read('reference')
