"""Measure geometry churn per persistent receiver on identical camera paths."""
from pathlib import Path
import json
import sys


def load(root, variant):
    rows = [r for line in (root / str(variant) / "frames.jsonl").read_text().splitlines()
            if (r := json.loads(line))["type"] == "motion"]
    assert [(r["route"], r["step"]) for r in rows] == [(i,j) for i in range(3) for j in range(25)]
    for row in rows:
        assert row["ok"] and row["triangles"] <= 120000 and row["rays"] <= 768
        assert row["blocks"] and (root / str(variant) / row["file"]).stat().st_size
        assert all(len(a)==len(set(a)) for a in row["blocks"].values())
    return rows


def measure(rows):
    changed = swaps = common = removed = added = 0
    for a,b in zip(rows,rows[1:]):
        x,y = a["blocks"],b["blocks"]
        swaps += len(x.keys() ^ y.keys())
        for key in x.keys() & y.keys():
            before,after = set(x[key]), set(y[key])
            common += 1
            changed += before != after
            removed += len(before-after)
            added += len(after-before)
    return dict(changed=changed, common=common, swaps=swaps, removed=removed, added=added,
                held=sum(r["held"] for r in rows), peak=max(r["triangles"] for r in rows),
                rays=sum(r["rays"] for r in rows), plan_ms=sum(r["plan_ms"] for r in rows))


if __name__ == "__main__":
    root = Path(sys.argv[1])
    old,new = [load(root,i) for i in range(2)]
    assert [r["dx"] for r in old] == [r["dx"] for r in new]
    assert not any(r["held"] for r in old)
    for i in range(3):
        data = [[r for r in rows if r["route"] == i] for rows in (old,new)]
        for n in (9,25):
            a,b = [measure(x[:n]) for x in data]
            print(i,n,a,b)
        assert b["held"] and b["common"] >= .95*a["common"]
        assert b["changed"] * a["common"] <= a["changed"] * b["common"]
