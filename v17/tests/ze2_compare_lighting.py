"""Compare the extracted Windows 006/007 smoke artifacts, fail on silent fallback."""
from pathlib import Path
from statistics import median
import csv
import sys
from ze2_compare_shared import compare, load, MODES


def light_counts(before, after):
    output = csv.writer(sys.stdout)
    output.writerow(['mode','phase','frames','lit_once','saved_triangles','total_triangles',
                     'saved_pct','extra_upload_bytes','old_optical_ms','new_optical_ms',
                     'old_wall_ms','new_wall_ms'])
    for mode in MODES:
        _, old = load(before/mode)
        _, new = load(after/mode)
        for phase in ('exterior_orbit','interior_turn','pool_reference'):
            prior = [r for r in old if r['phase']==phase]
            current = [r for r in new if r['phase']==phase]
            for r in current:
                unique, saved, groups = (r[key] for key in ('ze2_light_triangles','ze2_light_saved_triangles','ze2_light_groups'))
                total = r['escargot_plan_triangles']
                if not 0 <= groups <= unique <= saved <= total-unique:
                    raise ValueError(f'Invalid shared-light counts in {mode} {phase}')
                if (mode=='010-B' or phase=='pool_reference') and (unique or saved or groups):
                    raise ValueError('Unexpected sharing in control or single-receiver frame')
            def count(key):
                return sum(r[key] for r in current)
            saved, total = count('ze2_light_saved_triangles'), count('escargot_plan_triangles')
            if mode!='010-B' and phase!='pool_reference' and saved==0:
                raise ValueError(f'No shared lighting observed in {mode} {phase}')
            times = [round(median(r[key] for r in sample),4)
                     for key in ('escargot_optical_ms','wall_ms') for sample in (prior,current)]
            output.writerow([mode,phase,len(current),count('ze2_light_triangles'),saved,total,
                             round(100*saved/total,2),count('escargot_upload_bytes')-
                             sum(r['escargot_upload_bytes'] for r in prior),*times])


if __name__ == '__main__':
    before, after = map(Path,sys.argv[1:])
    compare(before,after)
    light_counts(before,after)
