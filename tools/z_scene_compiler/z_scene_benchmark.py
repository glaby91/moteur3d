"""ZSCENE PHOTO 001 launcher; preserve complete comparison groups in <=10 ZIPs."""
import argparse, hashlib, json, os, pathlib, shutil, subprocess, tempfile, zipfile

BACKENDS=('dx11','vulkan','lt1','lt2')
LIMIT=90_000_000
MAX_ZIPS=10

def sha(p):
    h=hashlib.sha256()
    with p.open('rb') as f:
        for chunk in iter(lambda:f.read(1048576),b''):h.update(chunk)
    return h.hexdigest()

def rows(p):return [json.loads(s) for s in p.read_text(encoding='utf-8-sig').splitlines() if s.strip()]

def groups_from_runs(raw,views):
    groups={};start={};end={};order=[]
    for backend in BACKENDS:
        for variant in ('master','compiled'):
            name=backend+'/'+variant;folder=raw/name;summary=rows(folder/'summary.jsonl');frames=rows(folder/'frames.jsonl')
            start[name]=next(x for x in summary if x['type']=='benchmark_start');end[name]=next(x for x in summary if x['type']=='benchmark_end')
            if start[name].get('campaign_revision')!='zscene-photo-001' or start[name].get('width')!=1920 or start[name].get('height')!=1080:raise ValueError('Wrong protocol '+name)
            if end[name]['completed_cases']!=2*views or end[name]['failed_cases']!=0:raise ValueError('Incomplete run '+name)
            for x in summary:
                if x['type']!='benchmark_case':continue
                camera=x['camera'];hour=x['hour'];configuration=x['configuration'];path=folder/x['capture']
                if path.parent!=folder or not path.is_file():raise ValueError('Missing capture '+str(path))
                # PNG signature and IHDR; prevent accidental thumbnail use.
                with path.open('rb') as f:header=f.read(24)
                if header[:8]!=b'\x89PNG\r\n\x1a\n' or int.from_bytes(header[16:20],'big')!=1920 or int.from_bytes(header[20:24],'big')!=1080:raise ValueError('Invalid PNG '+str(path))
                if camera not in groups:groups[camera]=[];order.append(camera)
                matching=[f for f in frames if f.get('camera')==camera and f.get('hour')==hour and f.get('configuration')==configuration and f.get('phase')==x.get('phase')]
                groups[camera].append(dict(name=name,summary=x,frames=matching,path=path,sha256=sha(path)))
    if len(order)!=views:raise ValueError('Camera count mismatch')
    expected={(b+'/'+v,h) for b in BACKENDS for v in ('master','compiled') for h in (14.75,23.)}
    for camera,entries in groups.items():
        if len(entries)!=16 or {(e['name'],e['summary']['hour']) for e in entries}!=expected:raise ValueError('Unpaired camera '+camera)
    return order,groups,start,end

def write_archive(path,cameras,groups,start,end,index):
    with zipfile.ZipFile(path,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=3) as z:
        manifest=dict(schema=1,part=index,cameras=cameras,runs=start,runEnd=end,images=[])
        for camera in cameras:
            for e in groups[camera]:
                dest=e['name']+'/'+e['path'].name;z.write(e['path'],dest)
                manifest['images'].append(dict(path=dest,sha256=e['sha256'],summary=e['summary'],frames=e['frames']))
        z.writestr('manifest.json',json.dumps(manifest,ensure_ascii=False,separators=(',',':')))
    return path.stat().st_size

def pack(raw,out,views,limit=LIMIT,max_zips=MAX_ZIPS):
    order,groups,start,end=groups_from_runs(raw,views)
    out.mkdir(parents=True,exist_ok=False);accepted=[];omitted=[];records=[];pending=[]
    try:
        for camera in order:
            if len(records)>=max_zips:omitted.append(camera);continue
            candidate=pending+[camera];path=out/'candidate.tmp'
            size=write_archive(path,candidate,groups,start,end,len(records)+1)
            if size<=limit:pending=candidate;continue
            path.unlink()
            if pending:
                n=len(records)+1;final=out/f'zscene-{n:02d}.zip';size=write_archive(final,pending,groups,start,end,n)
                if size>limit:raise RuntimeError('Archive limit exceeded')
                records.append(dict(file=final.name,bytes=size,sha256=sha(final),cameras=pending));accepted.extend(pending);pending=[]
            if len(records)>=max_zips:omitted.append(camera);continue
            size=write_archive(path,[camera],groups,start,end,len(records)+1);path.unlink()
            if size>limit:omitted.append(camera)
            else:pending=[camera]
        if pending:
            n=len(records)+1;final=out/f'zscene-{n:02d}.zip';size=write_archive(final,pending,groups,start,end,n)
            if size>limit or n>max_zips:raise RuntimeError('Archive limit exceeded')
            records.append(dict(file=final.name,bytes=size,sha256=sha(final),cameras=pending));accepted.extend(pending)
        (out/'candidate.tmp').unlink(missing_ok=True)
        for r in records:
            with zipfile.ZipFile(out/r['file']) as z:
                if z.testzip() is not None:raise ValueError('Corrupt ZIP')
        index=dict(schema=1,requestedPositions=views,retainedPositions=len(accepted),omittedCameras=omitted,archives=records,completeCameraGroups=True)
        (out/'index.json').write_text(json.dumps(index,indent=2),encoding='utf-8')
        if not accepted:raise ValueError('No complete camera group fits')
        return index
    except BaseException:
        # Keep raw results for diagnosis; do not publish incomplete archive set.
        shutil.rmtree(out,ignore_errors=True);raise

def main():
    p=argparse.ArgumentParser();p.add_argument('--exe',type=pathlib.Path,required=True);p.add_argument('--scene-set',type=pathlib.Path,required=True);p.add_argument('--out',type=pathlib.Path,required=True);p.add_argument('--views',type=int,default=100);a=p.parse_args()
    if not 1<=a.views<=100:raise ValueError('views must be 1..100')
    a.exe=a.exe.resolve();a.scene_set=a.scene_set.resolve();a.out=a.out.resolve()
    env=os.environ.copy();env['PATH']=str(a.exe.parent)+os.pathsep+env.get('PATH','');env['QT_PLUGIN_PATH']=str(a.exe.parent)
    if subprocess.check_output([str(a.exe),'--zscene-capabilities'],cwd=a.exe.parent,env=env,text=True).strip()!='ZSCENE PHOTO 001':raise ValueError('Wrong benchmark executable')
    a.out.mkdir(parents=True,exist_ok=False);raw=a.out/'raw'
    for backend in BACKENDS:
        for variant in ('master','compiled'):
            profile='master' if variant=='master' else 'lt' if backend.startswith('lt') else backend
            scene=a.scene_set/profile/'scene.json';folder=raw/backend/variant
            if not scene.is_file():raise ValueError('Missing scene '+str(scene))
            folder.mkdir(parents=True,exist_ok=False)
            subprocess.run([str(a.exe),str(scene),str(folder),'--scene-photo',backend,str(a.views)],cwd=a.exe.parent,env=env,check=True)
    print(json.dumps(pack(raw,a.out/'send',a.views),indent=2))
if __name__=='__main__':main()
