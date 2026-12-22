"""Static DXBC inspection; counts are not Intel EU ISA or dynamic instruction counts."""
from pathlib import Path
import collections
import csv
import re
import sys
root=Path(sys.argv[1] if len(sys.argv)>1 else ".")
rows=[]
for p in sorted((root/"dxbc").glob("*.asm")):
    txt=p.read_bytes().decode("utf-8",errors="replace").replace("\0","")
    ops=collections.Counter()
    decl=[]
    indexed=0
    dynamic=0
    for line in txt.splitlines():
        line=line.split("//",1)[0].strip()
        if not line: continue
        if line.startswith("dcl_"):
            if line.startswith(("dcl_temps","dcl_indexableTemp","dcl_thread_group")): decl.append(line)
            continue
        m=re.match(r"^(?:\d+:\s*)?([a-z][a-z0-9_]*)(?:\s|$)",line)
        if not m or m[1]=="cs_5_0": continue
        ops[m[1]]+=1
        if re.search(r"\bx\d+\[",line):
            indexed+=1
            if re.search(r"\bx\d+\[[^\]]*\br\d+",line): dynamic+=1
    rows.append({"variant":p.stem,"static_ops":sum(ops.values()),"indexed_lines":indexed,"dynamic_index_lines":dynamic,"mov":ops["mov"],"movc":ops["movc"],"switch":ops["switch"],"case":ops["case"],"if":sum(v for k,v in ops.items() if k.startswith("if_")),"ld_structured":ops["ld_structured"],"declarations":"; ".join(decl),"opcode_histogram":"; ".join(f"{k}:{v}" for k,v in sorted(ops.items()))})
assert len(rows)==18, f"Expected 17 variants plus repair, got {len(rows)}"
with (root/"DXBC_020_OPCODES.csv").open("w",newline="",encoding="utf-8") as f:
    w=csv.DictWriter(f,fieldnames=rows[0].keys());w.writeheader();w.writerows(rows)
for r in rows:
    print("OPCODES",r["variant"],"static",r["static_ops"],"indexed",r["indexed_lines"],"dynamic",r["dynamic_index_lines"],"movc",r["movc"],r["declarations"])
