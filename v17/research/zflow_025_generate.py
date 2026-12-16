"""Generate 025 shader variants from the real ZE2 literal. No engine edit."""
from pathlib import Path
import re,sys
out=Path(sys.argv[1] if len(sys.argv)>1 else "flow-shaders")
out.mkdir(parents=True,exist_ok=True)
src=Path("experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_escargot_trace_d3d11.h").read_text(encoding="utf-8")
base=re.search(r'inline constexpr char kTrace\[\] = R"\((.*?)\)";',src,re.S).group(1)
def once(s,a,b):
    assert s.count(a)==1,a
    return s.replace(a,b)
# Preserve the 025 original baseline after 026 adds the opt-in macro.
base=re.sub(r'#ifdef CSE_ZFLOW_RESIDUAL_026\n.*?\n#else\n(.*?)#endif\n',lambda m:m.group(1),base,flags=re.S)
base=once(base,"[numthreads(64,1,1)]","[numthreads(16,1,1)]")
a=base.index("    uint shiftCount=24u+sh;")
b=base.index("    // Exact restoring division",a)
residual="""    // N is the exact scaled mantissa numerator, P is one wide product.
    uint shiftCount=23u+sh;
    uint2 numerator=uint2(ma<<shiftCount,ma>>(32u-shiftCount));
    if(mantissa>=0x7ffffeu&&mantissa<=0x1000002u){
        for(uint attempt=0;attempt<3;++attempt){
            uint2 p=wideProduct(mantissa,mb);
            uint lo=numerator.x-p.x;
            uint hi=numerator.y-p.y-uint(numerator.x<p.x);
            bool negative=asint(hi)<0;
            // A high word outside the small signed interval is certainly
            // farther than half a divisor. The -2^32 case is not zero.
            bool small=negative?(hi==0xffffffffu&&lo!=0u):(hi==0u);
            uint mag=negative?0u-lo:lo;
            uint halfDiv=mb>>1;
            bool tooFar=!small||mag>halfDiv||
                (mag==halfDiv&&(mb&1u)==0u&&(mantissa&1u)!=0u);
            if(tooFar){mantissa=negative?mantissa-1u:mantissa+1u;continue;}
            return packQuotient(signBits,exponent,mantissa);
        }
    }
"""
def power(s):
    # Normal exponent gate identical to original. Exceptional path retains
    # native division, including signed zeros and subnormal behavior.
    s=once(s,"    precise float approx=a/b;\n","")
    s=once(s,"    if(ea==0u||eb==0u||ea==255u||eb==255u||exponent<=0||exponent>=254)return approx;\n    uint signBits=(aa^bb)&0x80000000u;",
        """    if(ea==0u||eb==0u||ea==255u||eb==255u||exponent<=0||exponent>=254){precise float exceptional=a/b;return exceptional;}
    uint signBits=(aa^bb)&0x80000000u;
    if(mb==0x800000u)return packQuotient(signBits,exponent,ma);
    precise float approx=a/b;""")
    return s
variants={"ref":base,"residual":base[:a]+residual+base[b:],"power":power(base),"combined":power(base[:a]+residual+base[b:])}
for name,s in variants.items():
    (out/f"trace_{name}.hlsl").write_text(s,encoding="utf-8")
    # Three independent divisions using the same real function; output bits
    # are checked against reference and normal-result CPU IEEE oracle.
    begin=s.index("[numthreads(16,1,1)]")
    iso=s[:begin]+"""[numthreads(16,1,1)]
void CSTrace(uint3 tid:SV_DispatchThreadID){
 uint i=tid.x;if(i>=queryCount)return;Query q=queries[i];
 Hit h;h.primitive=i;h.status=1;
 h.depth=cpuDivide(q.o.x,q.d.x);h.u=cpuDivide(q.o.y,q.d.y);h.v=cpuDivide(q.o.z,q.d.z);h.pad=0;
 hits[i]=h;
}
"""
    (out/f"divide_{name}.hlsl").write_text(iso,encoding="utf-8")
