"""Generate exact trace variants from the current engine HLSL.
No modification to production shader or BVH. Run from repository root.
"""
from pathlib import Path
import re
import sys
src=Path("experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_escargot_trace_d3d11.h").read_text(encoding="utf-8")
m=re.search(r'inline constexpr char kTrace\[\] = R"\((.*?)\)";',src,re.S)
assert m, "trace literal missing"
base=m.group(1)
def replace_once(s,a,b):
    assert s.count(a)==1, a
    return s.replace(a,b)
out=Path(sys.argv[1] if len(sys.argv)>1 else "slm-shaders")
out.mkdir(parents=True,exist_ok=True)
for group in (32,64,128):
    for slots in (0,1,8,32):
        assert slots<=group
        s=replace_once(base,"[numthreads(64,1,1)]",f"[numthreads({group},1,1)]")
        if slots:
            s=replace_once(s,"float cpuDivide(float a,float b);",f"""groupshared Node localNodes[{slots}];
Node readNode(uint i){{
    [branch] if(i<{slots}u)return localNodes[i];
    return nodes[i];
}}
float cpuDivide(float a,float b);""")
            for x in ("nodes[k]","nodes[0]","nodes[id]"):
                s=replace_once(s,x,x.replace("nodes[","readNode(").replace("]",")"))
            s=replace_once(s,"void CSTrace(uint3 tid:SV_DispatchThreadID){",f"""void CSTrace(uint3 tid:SV_DispatchThreadID,uint lane:SV_GroupIndex){{
    if(lane<{slots}u && lane<nodeCount)localNodes[lane]=nodes[lane];
    GroupMemoryBarrierWithGroupSync();""")
        (out/f"g{group}_s{slots}.hlsl").write_text(s,encoding="utf-8")
print("Generated 12 actual-engine CSTrace variants (3 thread-group sizes x 4 SLM sizes)")
