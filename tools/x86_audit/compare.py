#!/usr/bin/env python3
import csv,json,pathlib,sys,xml.etree.ElementTree as ET
root=pathlib.Path(sys.argv[1]);profiles=("baseline","inline","ltcg");data={};status={}
for p in profiles:
    d=root/("x86-audit-"+p);f=d/"machine-code.csv"
    if not f.exists() or not (d/"exports.json").exists():
        status[p]="missing or failed build/disassembly";continue
    with f.open() as stream:rows={r["binary"]:r for r in csv.DictReader(stream)}
    x=json.loads((d/"exports.json").read_text())
    tests=d/"ctest.xml"
    try:
        cases=list(ET.parse(tests).getroot().iter("testcase"))
        passed=bool(cases) and not any(c.find("failure") is not None or c.find("error") is not None or c.find("skipped") is not None for c in cases)
    except (OSError,ET.ParseError):passed=False
    data[p]=(rows,x);status[p]="CPU tests passed" if passed else "CPU tests incomplete or failed"
rows=[]
if "baseline" in data:
    base,be=data["baseline"]
    for p in profiles[1:]:
        if p not in data:continue
        new,ne=data[p];missing=sorted(set(base)-set(new));added=sorted(set(new)-set(base))
        if missing or added:status[p]+="; different binary inventory"
        for name in sorted(set(base)&set(new)):
            b,n=base[name],new[name];size=int(b["executable_section_bytes"]);ns=int(n["executable_section_bytes"])
            lost=sorted(set(be.get(name,[]))-set(ne.get(name,[])))
            more=sorted(set(ne.get(name,[]))-set(be.get(name,[])))
            rows.append(dict(profile=p,binary=name,base_code_bytes=size,new_code_bytes=ns,code_delta_pct=round(100*(ns/size-1),3) if size else None,
                             base_instructions=b["instructions"],new_instructions=n["instructions"],base_idiv=b["integer_divides"],new_idiv=n["integer_divides"],
                             base_calls=b["calls"],new_calls=n["calls"],base_conditional_jumps=b["conditional_jumps"],new_conditional_jumps=n["conditional_jumps"],
                             base_stack_operands=b["stack_operand_instructions"],new_stack_operands=n["stack_operand_instructions"],
                             base_ymm=b["ymm_operand_instructions"],new_ymm=n["ymm_operand_instructions"],
                             base_zmm=b["zmm_operand_instructions"],new_zmm=n["zmm_operand_instructions"],lost_exports=len(lost),added_exports=len(more)))
            if lost or more:status[p]+="; export differences in "+name
if rows:
    with (root/"comparison.csv").open("w",newline="") as f:
        w=csv.DictWriter(f,fieldnames=rows[0]);w.writeheader();w.writerows(rows)
(root/"comparison.json").write_text(json.dumps(dict(status=status,notes=["Static instructions are not executed instruction counts.","Stack references do not prove register spills.","Export equality is necessary, not sufficient for ABI compatibility.","No CPU timing or GPU frame-rate improvement inferred."]),indent=2))
print(json.dumps(status,indent=2))
if not rows:raise SystemExit("No comparable compiled profiles")
