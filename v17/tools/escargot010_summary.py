"""Summarize measured data only; no fabricated GPU metrics."""
import json, sys, statistics
from pathlib import Path
root=Path(sys.argv[1])
result={}
for p in sorted(root.glob("*/frames.jsonl")):
    rows=[]
    for line in p.read_text(encoding="utf-8").splitlines():
        try: rows.append(json.loads(line))
        except ValueError: pass
    frames=[r for r in rows if r.get("type")=="frame"]
    phases={}
    for phase in sorted({r["phase"] for r in frames}):
        f=[r for r in frames if r["phase"]==phase]
        steady=[r for r in f if r["frame"]>0] or f
        def stat(key):
            vals=[r[key] for r in steady if isinstance(r.get(key),(int,float))]
            return {"median":statistics.median(vals),"max":max(vals)} if vals else None
        def memory(key):
            vals=[r["memory"][key] for r in f if isinstance(r.get("memory",{}).get(key),(int,float))]
            return {"first":vals[0],"last":vals[-1],"max":max(vals),"delta":vals[-1]-vals[0]} if vals else None
        phases[phase]={"frames":len(f),"failed":sum(not r.get("ok") for r in f),"wall_ms":stat("wall_ms"),"execute_ms":stat("execute_ms"),"reported_render_ms":stat("reported_render_ms"),"planner_ms":stat("escargot_plan_total_ms"),"overlay_ms":stat("overlay_paint_ms"),"active_receivers":stat("escargot_plan_receivers"),"deferred":stat("escargot_plan_deferred"),"gpu_optical_ms":stat("escargot_optical_ms"),"triangles":stat("escargot_plan_submitted_triangles"),"private_mib":memory("private_mib"),"working_mib":memory("working_mib")}
    result[p.parent.name]={"metadata":next((r for r in rows if r.get("type")=="start"),{}),"phases":phases,"memory_checkpoints":[r for r in rows if r.get("type") not in ("frame",)],"completed":any(r.get("type")=="end" for r in rows)}
(root/"summary.json").write_text(json.dumps(result,indent=2),encoding="utf-8")
print(json.dumps(result,indent=2))
