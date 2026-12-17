#!/usr/bin/env python3
"""Audit the final linked PE, not intermediate /GL object files."""
import argparse, csv, hashlib, json, pathlib, re, shutil, struct, subprocess
from collections import Counter

def execute(args):
    p = subprocess.run(args, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True)
    return p.stdout.decode("utf-8", errors="replace")

def pe_sections(path):
    with path.open("rb") as f:
        if f.read(2) != b"MZ": raise ValueError(f"{path}: not PE")
        f.seek(0x3c); pe = struct.unpack("<I", f.read(4))[0]
        f.seek(pe)
        if f.read(4) != b"PE\0\0": raise ValueError(f"{path}: invalid PE")
        machine, count, _, _, _, opt, _ = struct.unpack("<HHIIIHH", f.read(20))
        if machine != 0x8664: raise ValueError(f"{path}: not AMD64")
        f.seek(pe+24+opt)
        sections = []
        for _ in range(count):
            name, vs, va, rs, rp, _, _, _, _, flags = struct.unpack("<8sIIIIIIHHI", f.read(40))
            sections.append(dict(name=name.rstrip(b"\0").decode("ascii", "replace"),
                                 virtual_bytes=vs, raw_bytes=rs, flags=flags))
        return sections

def export_names(s):
    return sorted(re.findall(r"(?m)^\s*Name:\s*(\S.*?)\s*$", "\n".join(
        re.findall(r"(?ms)^Export \{\s*.*?^\}", s))))
 
def main():
    a=argparse.ArgumentParser()
    a.add_argument("--build",type=pathlib.Path,required=True)
    a.add_argument("--out",type=pathlib.Path,required=True)
    a.add_argument("--profile",required=True)
    args=a.parse_args()
    out=args.out; out.mkdir(exist_ok=True,parents=True)
    objdump=shutil.which("llvm-objdump"); readobj=shutil.which("llvm-readobj")
    if not objdump or not readobj: raise RuntimeError("LLVM disassembler/readobj missing")
    (out/"llvm-version.txt").write_text(execute([objdump,"--version"]),encoding="utf-8")
    owned=re.compile(r"^(moteur3d|cse_|v17_|v16_)", re.I)
    binaries={}
    for p in sorted(args.build.rglob("*")):
        if not p.is_file() or p.suffix.lower() not in (".exe",".dll") or not owned.match(p.name):continue
        if "CMakeFiles" in p.parts or "Release" not in p.parts:continue
        h=hashlib.sha256(p.read_bytes()).hexdigest()
        key=p.name.lower()
        if key in binaries:
            if binaries[key][0]!=h:raise RuntimeError(f"Different linked binaries with name {key}")
            continue
        binaries[key]=(h,p)
    for required in ("moteur3d_v17.exe","moteur3d_v16_core.dll","cse_warp_scene_editor.exe"):
        if required not in binaries:raise RuntimeError(f"Missing {required}")
    rows=[]; exports={}
    asm_dir=out/"disassembly";asm_dir.mkdir(exist_ok=True)
    instruction=re.compile(r"^\s*[0-9a-fA-F]+:\s+([A-Za-z][A-Za-z0-9_.]*)\b(.*)$")
    for key,(h,p) in binaries.items():
        sections=pe_sections(p)
        assembly=execute([objdump,"-d","--no-show-raw-insn","--x86-asm-syntax=intel",str(p)])
        (asm_dir/(key+".asm")).write_text(assembly,encoding="utf-8")
        metadata=execute([readobj,"--file-headers","--sections","--coff-imports","--coff-exports",str(p)])
        (asm_dir/(key+".pe.txt")).write_text(metadata,encoding="utf-8")
        exports[key]=export_names(metadata)
        counts=Counter();stack=0;ymm=0;zmm=0
        for line in assembly.splitlines():
            m=instruction.match(line)
            if not m:continue
            op, operands=m.group(1).lower(),m.group(2).lower()
            counts[op]+=1
            if re.search(r"\[[^\]]*\b(?:rsp|rbp)\b",operands):stack+=1
            if re.search(r"\bymm[0-9]+\b",operands):ymm+=1
            if re.search(r"\bzmm[0-9]+\b",operands):zmm+=1
        if not counts:raise RuntimeError(f"No decoded instructions: {p}")
        (asm_dir/(key+".opcodes.json")).write_text(json.dumps(counts,indent=2),encoding="utf-8")
        rows.append(dict(binary=key,sha256=h,file_bytes=p.stat().st_size,
                         executable_section_bytes=sum(s["virtual_bytes"] for s in sections if s["flags"]&0x20000000),
                         instructions=sum(counts.values()),integer_divides=counts["idiv"]+counts["div"],
                         calls=sum(v for k,v in counts.items() if k.startswith("call")),
                         conditional_jumps=sum(v for k,v in counts.items() if k.startswith("j") and not k.startswith("jmp")),
                         stack_operand_instructions=stack,ymm_operand_instructions=ymm,zmm_operand_instructions=zmm,
                         exports=len(exports[key])))
    if not exports["moteur3d_v16_core.dll"]:raise RuntimeError("Core DLL export inventory is empty")
    with (out/"machine-code.csv").open("w",newline="",encoding="utf-8") as f:
        w=csv.DictWriter(f,fieldnames=rows[0].keys());w.writeheader();w.writerows(rows)
    (out/"exports.json").write_text(json.dumps(exports,indent=2),encoding="utf-8")
    print(f"{args.profile}: audited {len(rows)} final linked x64 binaries")

if __name__=="__main__":main()
