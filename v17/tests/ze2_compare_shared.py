"""Check 005/006 Windows smoke captures and planning signatures, then compare medians."""
from argparse import ArgumentParser
import json
from pathlib import Path
from statistics import median

MODES = ('010-B', 'ZE2-B', 'ZE2-night-B')
CAMERAS = {'v650_zorb_facade', 'v650_zorb_interieur', 'v7_pool_fresco'}
FIELDS = ('phase', 'lap', 'frame', 'escargot_resident_plan_signature',
          'escargot_plan_submitted_triangles', 'escargot_plan_sources',
          'escargot_plan_receivers', 'escargot_plan_index_visits',
          'escargot_plan_tested_objects', 'escargot_plan_locked_kept',
          'escargot_plan_locked_lost', 'escargot_plan_budget_cutoffs',
          'escargot_draws', 'escargot_layer_pixels', 'escargot_scissor_pixels')
TIMES = ('escargot_plan_rank_ms', 'escargot_plan_total_ms', 'wall_ms')


def load(folder):
    rows = [json.loads(line) for line in (folder/'frames.jsonl').read_text(encoding='utf-8-sig').splitlines() if line.strip()]
    frames = [r for r in rows if r['type'] == 'frame']
    captures = {r['camera'] for r in rows if r['type'] == 'capture' and r['ok']}
    if captures != CAMERAS or len(frames) != 11 or rows[-1]['type'] != 'end' or rows[-1]['failed']:
        raise ValueError(f'Incomplete diagnostic in {folder}')
    for row in frames:
        if not (row['ok'] and row['escargot_plan_valid'] and row['escargot_resident_plan_signature']
                and 0 < row['escargot_plan_submitted_triangles'] <= 120000):
            raise ValueError(f'Bad frame in {folder}: {row["phase"]}')
    return rows[0], frames


def compare(before, after):
    for mode in MODES:
        left, right = before/mode, after/mode
        meta, old = load(left)
        other, new = load(right)
        for key in ('adapter', 'adapter_software', 'hour', 'msaa', 'texture_resolution', 'atlas010'):
            if meta[key] != other[key]:
                raise ValueError(f'{mode} setting changed: {key}')
        for i, (a, b) in enumerate(zip(old, new)):
            for field in FIELDS:
                if a[field] != b[field]:
                    raise ValueError(f'{mode} frame {i} {field}: {a[field]} vs {b[field]}')
        for camera in sorted(CAMERAS):
            filename = camera+'.png'
            data = (left/filename).read_bytes()
            if not data.startswith(b'\x89PNG\r\n\x1a\n') or data != (right/filename).read_bytes():
                raise ValueError(f'{mode} capture differs: {camera}')
        for phase in ('exterior_orbit', 'interior_turn', 'pool_reference'):
            for key in TIMES:
                values = [median(r[key] for r in seq if r['phase'] == phase) for seq in (old,new)]
                print(mode,phase,key,*[round(v,4) for v in values])
    print('33 plans and 9 PNG files match')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('before', type=Path)
    parser.add_argument('after', type=Path)
    args = parser.parse_args()
    compare(args.before, args.after)
