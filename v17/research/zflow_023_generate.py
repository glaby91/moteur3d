"""Generate unchanged ZE2 trace with different group sizes, plus calibrated ALU control."""
from pathlib import Path
import re,sys
out=Path(sys.argv[1] if len(sys.argv)>1 else "flow-shaders")
out.mkdir(parents=True,exist_ok=True)
src=Path("experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_escargot_trace_d3d11.h").read_text(encoding="utf-8")
base=re.search(r'inline constexpr char kTrace\[\] = R"\((.*?)\)";',src,re.S).group(1)
assert base.count("[numthreads(64,1,1)]")==1
for n in (16,32,64,128):
    (out/f"trace_g{n}.hlsl").write_text(base.replace("[numthreads(64,1,1)]",f"[numthreads({n},1,1)]"),encoding="utf-8")
# Independent FP32 chains, runtime loop count. This is a ceiling diagnostic,
# not useful ZE2 work or a proposed production workload.
(out/"alu.hlsl").write_text("""
RWStructuredBuffer<float4> output:register(u0);
cbuffer Params:register(b0){uint count,steps,unused0,unused1;}
[numthreads(64,1,1)] void CSTrace(uint3 tid:SV_DispatchThreadID){
 uint i=tid.x;if(i>=count)return;
 precise float4 a=float4(float(i&255u)*.001,.25,.5,.75);
 [loop]for(uint k=0;k<steps;++k){
  a.x=a.x*.99931+.00017;
  a.y=a.y*.99873+.00031;
  a.z=a.z*.99791+.00047;
  a.w=a.w*.99683+.00061;
 }
 output[i]=a;
}
""",encoding="utf-8")
