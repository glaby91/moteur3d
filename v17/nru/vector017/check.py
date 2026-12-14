"""Reproduce the HD620 comparison without running a renderer."""
from pathlib import Path
import csv
from statistics import median, mean

def summarize(resolution):
    with (Path(__file__).parent/'hd620'/f'{resolution}p.csv').open() as f:
        rows=[{k:float(v) for k,v in row.items()} for row in csv.DictReader(f)]
    assert len(rows)==36
    for lod in (64,128,256):
        group=[r for r in rows if r['lod']==lod]
        assert sorted(r['angle'] for r in group)==list(range(0,360,30))
        assert all(0<=r['iou']<=1 and min(r['ref_ms'],r['nru_ms'])>0 for r in group)
        ref,nru=(median(r[k] for r in group) for k in ('ref_ms','nru_ms'))
        iou,depth,mae=(mean(r[k] for r in group) for k in ('iou','depth_mm','mae255'))
        print(f'{resolution}p {lod:3d} | {ref:.3f} {nru:.3f} ms | x{nru/ref:.2f} | {iou:.3%} | {depth:.2f} mm | {mae:.3f}/255')
    return sum(r['nru_ms']<r['ref_ms'] for r in rows)

if __name__=='__main__':
    wins=sum(summarize(h) for h in (1080,2160))
    print(f'NRU 016 faster in {wins}/72 paired measurements')
