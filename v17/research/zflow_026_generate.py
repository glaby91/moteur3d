"""Use the exact production kTrace + kPaths with the production opt-in."""
from pathlib import Path
import re,sys
src=Path("experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_escargot_trace_d3d11.h").read_text(encoding="utf-8")
out=Path(sys.argv[1]);out.mkdir(parents=True,exist_ok=True)
def literal(name):
    return re.search(r'inline constexpr char '+name+r'\[\] = R"\((.*?)\)";',src,re.S).group(1)
s=literal("kTrace")+literal("kPaths")
assert s.count("void CSTrace(")==s.count("void CSPaths(")==1
# Device::compile uses CSTrace. Only rename entry points, not code.
s=s.replace("void CSTrace(","void CSTraceUnused(").replace("void CSPaths(","void CSTrace(")
(out/"paths_ref.hlsl").write_text(s,encoding="utf-8")
(out/"paths_residual.hlsl").write_text("#define CSE_ZFLOW_RESIDUAL_026 1\n"+s,encoding="utf-8")
