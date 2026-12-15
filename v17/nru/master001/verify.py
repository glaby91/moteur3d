import sys, math, struct
from pathlib import Path
out=Path(sys.argv[1])
def read(name):
    with (out/(name+'.pfm')).open('rb') as f:
        assert f.readline()==b'PF\n'
        w,h=map(int,f.readline().split())
        scale=float(f.readline())
        assert abs(scale)==1 and (w,h)==(400,272)
        values=struct.unpack(('<' if scale<0 else '>')+str(w*h*3)+'f',f.read())
        assert all(map(math.isfinite,values)) and max(values)>0
        print(name,'peak',max(values),'mean',sum(values)/len(values))
        return values
ref=read('reference')
fine=read('detail')
master=read('master')
assert master!=fine
print('mean absolute linear difference for finer sampling',sum(abs(x-y) for x,y in zip(fine,ref))/len(ref))
