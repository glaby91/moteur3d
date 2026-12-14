"""Preserve original mesh, UV and instance files byte for byte as a fallback."""
import hashlib, json, sys, tarfile, subprocess, tempfile
from pathlib import Path
src,dst=map(Path,sys.argv[1:])
root=src.resolve().parent
paths={src.resolve()}
for sector in json.loads(src.read_text(encoding='utf-8-sig'))['sectors']:
    for key in ('geometry','instances','materials'):
        paths.update((root/path).resolve() for path in sector.get(key,[]))
with tempfile.TemporaryDirectory() as work:
    tar=Path(work)/'source.tar'
    with tarfile.open(tar,'w') as archive:
        for path in sorted(paths):
            if not path.is_file(): raise ValueError(path)
            archive.add(path,arcname=path.relative_to(root))
    subprocess.run(['zstd','-q','-6',tar,'-o',dst],check=True)
    raw=subprocess.check_output(['zstd','-dc',dst])
    assert hashlib.sha256(raw).digest()==hashlib.sha256(tar.read_bytes()).digest()
    print(len(paths),len(raw),dst.stat().st_size)
