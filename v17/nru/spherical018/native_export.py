"""Build real WARP frame descriptors for native NPM compute.
Far patterns use original page addresses. Near patches use the existing CPU
mesh-free projection; native shader composes both. No scene geometry is read.
"""
import argparse,json,math,struct
from pathlib import Path
import numpy as np
from runtime import Instance,Session,basis
from nearfield import face_plan,project_box
from reproject import project_samples
from viewbank import convert
from npm_hybrid import HybridLibrary

def export(lib,objs,cam,w,h,path):
    eye=np.asarray(cam['position']);right,up,forward=basis(np.asarray(cam['target'])-eye)
    f=w/(2*math.tan(math.radians(float(cam.get('fovDegrees',70)))/2))
    arena=bytearray();pages={};draws=[];tx=(w+7)//8;ty=(h+7)//8;tiles=[[] for _ in range(tx*ty)]
    def page(key,rgba,depth):
        if key not in pages:
            off=len(arena);arena.extend(np.ascontiguousarray(rgba,dtype=np.uint8).tobytes());dep=len(arena)
            arena.extend(np.ascontiguousarray(depth,dtype='<f4').tobytes());pages[key]=(off,dep)
        return pages[key]
    for i,obj in enumerate(objs):
        p=np.asarray(obj.center)-eye;x,y,z=p@right,p@up,p@forward;r=obj.radius
        if z+r<=.05:continue
        mode=0
        if z-r<=.05 or obj.box_half is not None:
            if obj.box_half is None:
                sx=w/(2*f);sy=h/(2*f)
                if abs(x)-z*sx>r*math.sqrt(1+sx*sx) or abs(y)-z*sy>r*math.sqrt(1+sy*sy):continue
                rgba,depth=project_samples(lib[obj.asset],obj,p,right,up,forward,f,w,h)
                yy,xx=np.nonzero(rgba[...,3])
                if not len(xx):continue
                L,T,R,B=int(xx.min()),int(yy.min()),int(xx.max()+1),int(yy.max()+1)
                rgba=rgba[T:B,L:R];depth=depth[T:B,L:R]
            else:
                plan=face_plan(obj.box_half,obj.yaw,p,right,up,forward,f,w,h)
                if not plan:continue
                rgba,depth,(L,T,R,B)=project_box(lib[obj.asset],obj.box_half,obj.yaw,p,right,up,forward,f,w,h,plan=plan,crop=True)
                if not np.any(rgba[...,3]):continue
            co,do=page(('near',i),rgba,depth);nh,nw=depth.shape;l,t=L,T;d=1;z=0;r=1;mode=1
        else:
            d=max(1,math.ceil(2*f*r/z));l=math.floor(w*.5+f*x/z-d/2);t=math.floor(h*.5-f*y/z-d/2)
            L,T,R,B=max(0,l),max(0,t),min(w,l+d),min(h,t+d)
            if L>=R or T>=B:continue
            m=lib[obj.asset];c,s=math.cos(obj.yaw),math.sin(obj.yaw);x,y,zz=-p
            angle=m.select((c*x-s*zz,y,s*x+c*zz));rgba=m.rgba[angle];depth=m.depth[angle]
            co,do=page((obj.asset,angle),rgba,depth);nh,nw=depth.shape
        idx=len(draws);draws.append(struct.pack('<4I2i2I2f2I',co,do,nw,nh,l,t,d,i,z,r,mode,0))
        for yy in range(T//8,(B-1)//8+1):
            for xx in range(L//8,(R-1)//8+1):tiles[yy*tx+xx].append(idx)
    if len(arena)>128<<20:raise MemoryError(f'frame pages exceed 128 MiB: {len(arena)}')
    indices=[];table=[]
    for tile in tiles:table.append((len(indices),len(tile)));indices.extend(tile)
    with path.open('wb') as out:
        out.write(struct.pack('<6I',w,h,len(arena),len(draws),len(table),len(indices)))
        out.write(arena);out.write(b''.join(draws));out.write(np.asarray(table,dtype='<u4').tobytes());out.write(np.asarray(indices,dtype='<u4').tobytes())
    return dict(pages=len(pages),bytes=len(arena),draws=len(draws),indices=len(indices))

def main():
    p=argparse.ArgumentParser();p.add_argument('library',type=Path);p.add_argument('out',type=Path);a=p.parse_args()
    a.out.mkdir(parents=True,exist_ok=True);bank=a.out/'views';bank.mkdir(exist_ok=True)
    for src in sorted((a.library/'assets').glob('*.nru')):convert(src,bank/(src.stem+'.nrv'))
    m=json.loads((a.library/'scene.json').read_text());objs=[Instance(**r) for r in m['instances']];lib=HybridLibrary(bank)
    for name in ('v4_piscine','v4_place'):
        cam=m['cameras'][name];w,h=960,540
        print(name,export(lib,objs,cam,w,h,a.out/(name+'.bin')),flush=True)
        im,_=Session(lib).render((w,h),objs,eye=cam['position'],target=cam['target'],hfov=float(cam.get('fovDegrees',70)))
        im.save(a.out/(name+'.png'))
if __name__=='__main__':main()
