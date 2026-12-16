"""Generate independent latency microkernels and exact ZE2 variants."""
from pathlib import Path
import re,sys
out=Path(sys.argv[1] if len(sys.argv)>1 else "flow-shaders")
out.mkdir(parents=True,exist_ok=True)
src=Path("experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_escargot_trace_d3d11.h").read_text(encoding="utf-8")
base=re.search(r'inline constexpr char kTrace\[\] = R"\((.*?)\)";',src,re.S).group(1)
def rep(s,a,b):
    assert s.count(a)==1,a
    return s.replace(a,b)
(out/"trace_ref.hlsl").write_text(base,encoding="utf-8")
# Preserve exact child sorting, arithmetic and error checks. Stage independent
# child records before testing slabs. Compiler may reschedule them itself.
s=rep(base,"bool childDistance(uint k,uint parent,Query q,float3 inverse,float high,out float distance){","bool childDistance(Node child,uint k,uint parent,Query q,float3 inverse,float high,out float distance){")
s=rep(s,"if(box(nodes[k],q.o,q.d,inverse,q.low,high,t))distance=t;","if(box(child,q.o,q.d,inverse,q.low,high,t))distance=t;")
a=s.index("            bool ok0=childDistance(")
b=s.index("            compareFarFirst(k0,d0,k1,d1);",a)
s=s[:a]+"""            if(k0>=nodeCount||k0==id||k1>=nodeCount||k1==id){h.status=2;break;}
            if(node.children>=3&&(k2>=nodeCount||k2==id)){h.status=2;break;}
            if(node.children==4&&(k3>=nodeCount||k3==id)){h.status=2;break;}
            Node c0=nodes[k0],c1=nodes[k1];
            Node c2=c0,c3=c0;
            if(node.children>=3)c2=nodes[k2];
            if(node.children==4)c3=nodes[k3];
            childDistance(c0,k0,id,q,inverse,h.depth,d0);
            childDistance(c1,k1,id,q,inverse,h.depth,d1);
            if(node.children>=3)childDistance(c2,k2,id,q,inverse,h.depth,d2);
            if(node.children==4)childDistance(c3,k3,id,q,inverse,h.depth,d3);
"""+s[b:]
(out/"trace_prefetch.hlsl").write_text(s,encoding="utf-8")
# Separate exact triangle kernel: same hitTriangle and Query.
s=rep(base,"uint i=tid.x;if(i<queryCount)hits[i]=traceOne(queries[i]);","""uint i=tid.x;if(i>=queryCount)return;
    Query q=queries[i];Hit h;h.primitive=0xffffffffu;h.status=0;h.depth=3.402823466e38;h.u=0;h.v=0;h.pad=0;
    uint slot=i%triangleCount;float t,u,v;
    if(hitTriangle(triangles[slot],q,h.depth,t,u,v)){h.primitive=order[slot];h.status=1;h.depth=t;h.u=u;h.v=v;}
    hits[i]=h;""")
(out/"triangle.hlsl").write_text(s,encoding="utf-8")
common="""StructuredBuffer<uint> data:register(t0);
Texture2D<uint> tex:register(t1);
RWStructuredBuffer<uint4> output:register(u0);
cbuffer Params:register(b0){uint count,mask,steps,seed;}
uint mix(uint x){return (x^ (x>>13))*1664525u+1013904223u;}
[numthreads(64,1,1)] void CSTrace(uint3 tid:SV_DispatchThreadID){
 uint i=tid.x;if(i>=count)return;
 uint a=(i*4u+seed)&mask,b=(a+1u)&mask,c=(a+2u)&mask,d=(a+3u)&mask;
"""
end=" output[i]=uint4(a,b,c,d);\n}\n"
for kind in ("alu","chase"):
    for schedule in ("serial","interleave"):
        expr=lambda v: f"mix({v})" if kind=="alu" else f"data[{v}]&mask"
        if schedule=="serial":
            body="".join(f" [loop]for(uint k=0;k<steps;++k){v}={expr(v)};\n" for v in "abcd")
        else:
            body=" [loop]for(uint k=0;k<steps;++k){"+ "".join(f"{v}={expr(v)};" for v in "abcd")+"}\n"
        (out/f"{kind}_{schedule}.hlsl").write_text(common+body+end,encoding="utf-8")
for kind in ("linear","random","texture"):
    address="(i*4u+k*256u)&mask" if kind!="random" else "mix(i*4u+k*256u+seed)&mask"
    load=lambda j: f"tex.Load(int3(int(({j})&1023u),int((({j})&mask)>>10u),0))" if kind=="texture" else f"data[({j})&mask]"
    body=" [loop]for(uint k=0;k<steps;++k){uint p="+address+";"+ "".join(f"{v}+={load('p+'+str(j)+'u')};" for j,v in enumerate("abcd"))+"}\n"
    (out/f"{kind}.hlsl").write_text(common+body+end,encoding="utf-8")
# Representative diffuse/attenuation arithmetic, not full production lighting.
light=""" precise float3 p=float3(float(i&255u)*.01,float((i>>8)&255u)*.01,.5);
 precise float3 sum=0;
 [loop]for(uint k=0;k<steps;++k){
  uint j=(i+k)&mask;uint q=data[j];
  float3 dv=float3(float(q&255u)*.02,float((q>>8)&255u)*.02,2.0)-p;
  float r2=dot(dv,dv);float inv=rsqrt(max(r2,.01));
  float atten=saturate(1.0-sqrt(r2)*.1);
  sum+=float3(.75,.5,.25)*(atten*atten*saturate(dv.z*inv));
 }
 a=asuint(sum.x);b=asuint(sum.y);c=asuint(sum.z);d=steps;
"""
(out/"lighting.hlsl").write_text(common+light+end,encoding="utf-8")
print("Z-FLOW: 8 microkernels, triangle and 2 actual trace variants")
