"""ZE2 offline regression: pass the extracted benchmark-civic folder."""
from pathlib import Path
import csv
import subprocess
import sys
import tempfile

tests = Path(__file__).resolve().parent
scene = Path(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as work:
    binary = Path(work)/'ze2-route'
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-pedantic',
                    '-O3',str(tests/'ze2_route.cpp'),'-o',str(binary)],check=True)
    data = subprocess.check_output([sys.executable,str(tests/'ze2_scene.py'),str(scene)])
    results = {}
    for mode in ('box','tight'):
        args = [binary] + (['tight'] if mode=='tight' else [])
        output = subprocess.check_output(args,input=data)
        Path('ze2-'+mode+'.csv').write_bytes(output)
        rows = list(csv.DictReader(output.decode().splitlines()))
        if len(rows)!=80:
            raise ValueError('incomplete route')
        for r in rows:
            key = mode,int(r['route']),int(r['cap']),float(r['bonus'])
            if key in results or not (0<float(r['mean_slots'])<=key[2] and 0<=float(r['coverage'])<=1):
                raise ValueError(r)
            results[key] = r
    for route in range(4):
        base = results['box',route,24,0]
        fast = results['tight',route,64,1.35]
        unlocked = results['tight',route,64,1]
        print(route, base, fast)
        if float(fast['coverage'])<max(.95,float(base['coverage'])):
            raise ValueError('receiver coverage regression')
        if float(fast['changes_per_frame'])>float(unlocked['changes_per_frame']):
            raise ValueError('history regression')
