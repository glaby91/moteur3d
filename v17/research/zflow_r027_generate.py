"""Compile the real PSMain and test actual four-tap shadow functions separately."""
from pathlib import Path
import re,sys
src=Path("experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_directx11_raster_shader.h").read_text(encoding="utf-8")
out=Path(sys.argv[1]);out.mkdir(parents=True,exist_ok=True)
def literal(name):return re.search(r'inline constexpr char '+name+r'\[\] = R"\((.*?)\)";',src,re.S).group(1)
full="".join(literal(n) for n in ("kShader","kShadow005Continuation","kEscargotGpuShader","kShaderAfterEscargot","kShaderPart2"))
prefix="#define CSE_LT25_MAIN_012 1\n#define M3D_V17_OPTIMIZE_PIXELS 1\n#define M3D_V17_LIGHT_AABB_CULL 1\n"
(out/"raster_ref.hlsl").write_text(prefix+full,encoding="utf-8")
(out/"raster_candidate.hlsl").write_text(prefix+"#define CSE_ZFLOW_RASTER_027 1\n"+full,encoding="utf-8")
# Exact functions, with a minimal test ABI for fields used by them.
base=literal("kShader")
funcs=base[base.index("float zShadow005Depth("):base.index("float zShadow005GlobalVisibility(")]
start=full.index("            float visible=0.0;",full.index("float visible=zShadow027Quad("))
end=full.index("            #endif",start)
loop=full[start:end]
assert "zShadow004Cell" in loop and "zShadow027Quad" not in loop
head="""cbuffer Params:register(b0){float4 zShadowDirection;float4 zShadowDualUp;float shadowSize;uint queryCount;float2 padding;}
Texture2D<float> shadowDepth:register(t1);
Texture2D<float4> shadowEdgeAtlas:register(t40);
struct Query{float2 sc;float receiver;float bias;float2 slope;float2 pad;};
StructuredBuffer<Query> queries:register(t41);
RWStructuredBuffer<uint> hits:register(u0);
"""
for name,body in (("ref",loop),("candidate","float visible=zShadow027Quad(cell,f,shadowCoord,shadowDistance,receiverSlope,receiverBias);")):
    s=head+("#define CSE_ZFLOW_RASTER_027 1\n" if name=="candidate" else "")+funcs+"""
[numthreads(64,1,1)]
void CSTrace(uint3 tid:SV_DispatchThreadID){
 uint i=tid.x;if(i>=queryCount)return;Query q=queries[i];
 float2 shadowCoord=q.sc;int2 cell=int2(floor(shadowCoord));float2 f=shadowCoord-float2(cell);
 float shadowDistance=q.receiver,receiverBias=q.bias;float2 receiverSlope=q.slope;
"""+body+"\nhits[i]=asuint(visible);\n}\n"
    (out/f"shadow_{name}.hlsl").write_text(s,encoding="utf-8")
