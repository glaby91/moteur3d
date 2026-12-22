"""ZE2 020: threshold controls, packed stack, explicit UAV and stackless DFS."""
from pathlib import Path
import re,sys
src=Path("experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_escargot_trace_d3d11.h").read_text(encoding="utf-8")
m=re.search(r'inline constexpr char kTrace\[\] = R"\((.*?)\)";',src,re.S)
assert m
base=m.group(1)
def rep(s,a,b):
    assert s.count(a)==1,a
    return s.replace(a,b)
out=Path(sys.argv[1] if len(sys.argv)>1 else "register-shaders")
out.mkdir(parents=True,exist_ok=True)
variants=[(64,n,0) for n in (8,36,37,38,39,40,128)]
variants += [(64,n,4) for n in (16,32,40,64,128)]
variants += [(g,0,5) for g in (16,32,64)]
variants += [(64,n,6) for n in (32,128)]
for group,cap,mode in variants:
    s=rep(base,"[numthreads(64,1,1)]",f"[numthreads({group},1,1)]")
    if mode==5:
        begin=s.index("    uint stack[128];")
        end=s.index("    return h;",begin)
        s=s[:begin]+"""    // Requires validated preorder DFS layout and forward escape links in pad.
    // The full reference remains available on any structural error.
    uint id=0,visited=0;
    while(id<nodeCount){
        if(++visited>nodeCount){h.status=2;break;}
        Node node=nodes[id];uint next=node.pad;float nearT;
        if(next<=id||next>nodeCount){h.status=2;break;}
        if(!box(node,q.o,q.d,inverse,q.low,h.depth,nearT)){id=next;continue;}
        if(node.count){
            if(node.first>orderCount||node.count>orderCount-node.first){h.status=2;break;}
            for(uint j=0;j<node.count;++j){
                uint p=order[node.first+j];if(p>=triangleCount){h.status=2;break;}
                if(p==q.previousPrimitive)continue;
                float t,u,v;if(hitTriangle(triangles[node.first+j],q,h.depth,t,u,v)&&(t<h.depth||(t==h.depth&&p<h.primitive))){
                    h.primitive=p;h.status=1;h.depth=t;h.u=u;h.v=v;
                }
            }
            if(h.status==2)break;
            id=next;
        }else{
            if(node.children<2||node.children>4||node.c0!=id+1||node.c0>=next){h.status=2;break;}
            id=node.c0;
        }
    }
"""+s[end:]
    elif mode==0:
        s=rep(s,"uint stack[128];float stackNear[128];",f"uint stack[{cap}];float stackNear[{cap}];")
        s=rep(s,"if(top+count>128)",f"if(top+count>{cap})")
    else:
        s=rep(s,"if(top+count>128)",f"if(top+count>{cap})")
        if mode==4:
            s=rep(s,"uint stack[128];float stackNear[128];",f"uint2 stack[{cap}];")
            expr="stack"
        else:
            s=rep(s,"RWStructuredBuffer<Hit> hits:register(u0);","RWStructuredBuffer<Hit> hits:register(u0);\nRWStructuredBuffer<uint2> explicitStack:register(u1);")
            s=rep(s,"Hit traceOnePrepared(Query q,float3 inverse)","Hit traceOnePrepared(Query q,float3 inverse,uint rayIndex)")
            s=rep(s,"uint stack[128];float stackNear[128];",f"uint stackBase=rayIndex*{cap}u;")
            s=rep(s,"Hit traceOne(Query q){return traceOnePrepared(q,traceInverse(q.d));}","Hit traceOne(Query q,uint i){return traceOnePrepared(q,traceInverse(q.d),i);}")
            s=rep(s,"hits[i]=traceOne(queries[i]);","hits[i]=traceOne(queries[i],i);")
            expr="explicitStack"
        def at(index):
            return f"{expr}[{index}]" if mode==4 else f"{expr}[stackBase+{index}]"
        s=rep(s,"stack[top]=0;stackNear[top++]=n;",f"{at('top')}=uint2(0,asuint(n));++top;")
        s=rep(s,"--top;uint id=stack[top];float nearT=stackNear[top];",f"--top;uint2 item={at('top')};uint id=item.x;float nearT=asfloat(item.y);")
        for k in range(4):
            s=rep(s,f"stack[top]=k{k};stackNear[top]=d{k};++top;",f"{at('top')}=uint2(k{k},asuint(d{k}));++top;")
    (out/f"g{group}_c{cap}_r{mode}.hlsl").write_text(s,encoding="utf-8")
repair=rep(base,"if(i<queryCount)hits[i]=traceOne(queries[i]);","if(i<queryCount && hits[i].status==2u)hits[i]=traceOne(queries[i]);")
(out/"repair.hlsl").write_text(repair,encoding="utf-8")
print("17 actual-engine variants plus repair generated")
