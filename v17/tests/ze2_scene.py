"""Feed the V17.650 authored panels and orbit presets to the standalone test."""
import json
import pathlib
import sys
root = pathlib.Path(sys.argv[1])
def read(k):
    return json.loads((root/k/'v17_650-z-orb.json').read_text(encoding='utf-8'))
meshes = {m['id']: m for m in read('geometry')['meshes']}
panels = [i for i in read('instances')['instances'] if i['material']=='v650_zorb_mirror']
assert len(panels)==620
print(len(panels))
for i in panels:
    assert i['rotationY']==0 and i['size']==[1,1,1] and i['planarReflection']=='enabled'
    m=meshes[i['geometry']]
    print(len(m['faces']))
    for f in m['faces']:
        assert len(f)==3
        for j in f:
            print(*(a+b for a,b in zip(m['vertices'][j],i['position'])))
cams={c['id']:c for c in read('cameras')['cameras']}
for name in ['facade','interieur','ouest','interieur_retour']:
    c=cams['v650_zorb_'+name]
    print(*c['position'],*c['target'],c['fovDegrees'])
