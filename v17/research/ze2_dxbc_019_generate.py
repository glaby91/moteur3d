"""Create original-engine shader variants plus an exact overflow repair shader."""
from pathlib import Path
import re
import sys
src=Path("experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_escargot_trace_d3d11.h").read_text(encoding="utf-8")
m=re.search(r'inline constexpr char kTrace\[\] = R"\((.*?)\)";',src,re.S)
assert m
base=m.group(1)
def rep(s,a,b):
    assert s.count(a)==1,a
    return s.replace(a,b)
out=Path(sys.argv[1] if len(sys.argv)>1 else "register-shaders")
out.mkdir(parents=True,exist_ok=True)
for group in (64,):
    for capacity,compact in [(n,0) for n in (8,16,24,31,32,33,36,40,44,48,52,56,60,63,64,65,96,128)]+[(32,1),(32,2),(32,3)]:
        s=rep(base,"[numthreads(64,1,1)]",f"[numthreads({group},1,1)]")
        storage={2:64,3:128}.get(compact,capacity)
        s=rep(s,"uint stack[128];float stackNear[128];",f"uint stack[{storage}];"+("" if compact==1 else f"float stackNear[{storage}];"))
        s=rep(s,"if(top+count>128)",f"if(top+count>{capacity})")
        if compact==1:
            s=rep(s,"stack[top]=0;stackNear[top++]=n;","stack[top++]=0;")
            s=rep(s,"--top;uint id=stack[top];float nearT=stackNear[top];","--top;uint id=stack[top];float nearT;")
            s=rep(s,"if(nearT>h.depth)continue;\n        Node node=nodes[id];","Node node=nodes[id];\n        if(!box(node,q.o,q.d,inverse,q.low,h.depth,nearT))continue;")
            for k in range(4):
                s=rep(s,f"stack[top]=k{k};stackNear[top]=d{k};++top;",f"stack[top++]=k{k};")
        (out/f"g{group}_c{capacity}_r{compact}.hlsl").write_text(s,encoding="utf-8")
repair=rep(base,"if(i<queryCount)hits[i]=traceOne(queries[i]);","if(i<queryCount && hits[i].status==2u)hits[i]=traceOne(queries[i]);")
(out/"repair.hlsl").write_text(repair,encoding="utf-8")
print("21 capacity sweep trace variants plus exact reference repair generated.")
