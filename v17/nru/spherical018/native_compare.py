import sys,json
from pathlib import Path
import numpy as np
from PIL import Image
root=Path(sys.argv[1]);report={}
for name in ('v4_piscine','v4_place'):
    ref=np.asarray(Image.open(root/(name+'.png')).convert('RGB'))
    out=np.fromfile(root/(name+'.raw'),dtype=np.uint8).reshape(ref.shape[:2]+(4,))[...,:3]
    Image.fromarray(out).save(root/(name+'-native.png'))
    diff=np.abs(out.astype(np.int16)-ref.astype(np.int16))
    report[name]=dict(mismatch_pixels=int(np.count_nonzero(np.any(diff,axis=2))),mean_absolute_error=float(diff.mean()),maximum_error=int(diff.max()))
(root/'report.json').write_text(json.dumps(report,indent=2));print(json.dumps(report,indent=2))
# Float32 GPU depth versus CPU proxy precision can affect exact ties.
# Do not silently accept differences: keep images even on gate failure.
assert all(x['mismatch_pixels']==0 for x in report.values()),'native CPU pixel parity not achieved'
