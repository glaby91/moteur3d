"""NRU016 offscreen WebGPU comparison. No WARP state is changed."""
import argparse, csv, json, math, sys, time
from pathlib import Path
import numpy as np
from PIL import Image,ImageDraw,ImageFont
import wgpu as w
B=w.BufferUsage
HERE=Path(__file__).resolve().parent

class Renderer:
    def __init__(self,data,width,height):
        self.w,self.h=width,height
        self.adapter=w.gpu.request_adapter_sync(power_preference='high-performance')
        print(dict(self.adapter.info),flush=True)
        d=self.d=self.adapter.request_device_sync()
        self.cam=d.create_buffer(size=64,usage=B.UNIFORM|B.COPY_DST)
        self.tex=d.create_texture(size=(width,height,1),format='rgba16float',
                                  usage=w.TextureUsage.RENDER_ATTACHMENT|w.TextureUsage.COPY_SRC)
        self.color=self.tex.create_view()
        self.depth=d.create_texture(size=(width,height,1),format='depth24plus',
                                     usage=w.TextureUsage.RENDER_ATTACHMENT).create_view()
        def shader(name):
            return d.create_shader_module(code=(HERE/name).read_text())
        self.compute=d.create_compute_pipeline(layout='auto',compute=dict(module=shader('reconstruct.wgsl'),entry_point='build'))
        self.src=d.create_buffer_with_data(data=data['samples'],usage=B.STORAGE)
        self.pipes=[]
        for stride in (12,16):
            src=(HERE/'view.wgsl').read_text()
            if stride==12: src=src.replace('let n=lookup(in.p,in.n);','let n=normalize(in.n);')
            module=d.create_shader_module(code=src)
            attrs=[dict(format='float32x3',offset=i*stride,shader_location=i) for i in range(2)]
            pipe=d.create_render_pipeline(layout='auto',vertex=dict(module=module,entry_point='draw',
                buffers=[dict(array_stride=stride*2,attributes=attrs)]),
                primitive=dict(topology='triangle-list',cull_mode='none'),
                depth_stencil=dict(format='depth24plus',depth_compare='less',depth_write_enabled=True),
                fragment=dict(module=module,entry_point='shade',targets=[dict(format='rgba16float')]))
            self.pipes.append((pipe,self.bind(pipe,[self.cam] if stride==12 else [self.cam,self.src])))
        self.ref=d.create_buffer_with_data(data=data['reference'],usage=B.VERTEX)
        self.n=len(data['reference'])*3
        self.grid=int(data['grid'])
        self.width=int(data['width'])
        self.scale=float(np.linalg.norm(data['reference'][:,:,:3],axis=2).max())

    def bind(self,pipe,buffers):
        return self.d.create_bind_group(layout=pipe.get_bind_group_layout(0),
            entries=[dict(binding=i,resource=dict(buffer=b)) for i,b in enumerate(buffers)])

    def build(self,lod):
        if not 16<=lod<=self.grid or self.grid%lod or lod%2: raise ValueError('bad LOD')
        d=self.d
        params=d.create_buffer_with_data(data=np.array([lod,self.grid,self.width,0],'u4'),usage=B.UNIFORM)
        count=lod*lod//2
        self.num=(count-lod)*6
        self.v=d.create_buffer(size=count*32,usage=B.STORAGE|B.VERTEX)
        self.i=d.create_buffer(size=self.num*4,usage=B.STORAGE|B.INDEX)
        bg=self.bind(self.compute,[params,self.src,self.v,self.i])
        start=time.perf_counter()
        enc=d.create_command_encoder()
        p=enc.begin_compute_pass()
        p.set_pipeline(self.compute)
        p.set_bind_group(0,bg)
        p.dispatch_workgroups((count+63)//64)
        p.end()
        d.queue.submit([enc.finish()])
        d.queue.on_submitted_work_done_sync()
        return (time.perf_counter()-start)*1000

    def camera(self,angle,elevation):
        a,b=map(math.radians,(angle,elevation))
        eye=np.array([math.cos(b)*math.sin(a),math.sin(b),math.cos(b)*math.cos(a)])
        right=np.array([math.cos(a),0,-math.sin(a)])
        up=np.cross(eye,right)
        mat=np.array([eye*self.scale*2.7,right*2.25*self.h/self.w,up*2.25,-eye])
        self.d.queue.write_buffer(self.cam,0,np.pad(mat,((0,0),(0,1))).astype('f4'))

    def frame(self,mode):
        d=self.d
        enc=d.create_command_encoder()
        p=enc.begin_render_pass(color_attachments=[dict(view=self.color,resolve_target=None,
            load_op='clear',store_op='store',clear_value=(.035,.059,.09,0))],
            depth_stencil_attachment=dict(view=self.depth,depth_clear_value=1.,
            depth_load_op='clear',depth_store_op='discard'))
        pipe,bg=self.pipes[mode]
        p.set_pipeline(pipe)
        p.set_bind_group(0,bg)
        p.set_vertex_buffer(0,self.v if mode else self.ref)
        if mode:
            p.set_index_buffer(self.i,'uint32')
            p.draw_indexed(self.num)
        else: p.draw(self.n)
        p.end()
        start=time.perf_counter()
        d.queue.submit([enc.finish()])
        d.queue.on_submitted_work_done_sync()
        return (time.perf_counter()-start)*1000

    def read(self):
        raw=self.d.queue.read_texture(dict(texture=self.tex),
            dict(bytes_per_row=self.w*8,rows_per_image=self.h),(self.w,self.h,1))
        return np.frombuffer(raw,'f2').reshape(self.h,self.w,4).astype('f4')

def measure(a,b):
    if not np.isfinite(a).all() or not np.isfinite(b).all(): raise ValueError('nonfinite')
    x,y=a[:,:,3]>0,b[:,:,3]>0
    both=x&y
    union=x|y
    if not both.any(): raise ValueError('no overlap')
    delta=np.abs(a-b)
    return dict(iou=float(both.sum()/union.sum()),mae255=float(delta[:,:,:3][union].mean()*255),
                depth_mm=float(delta[:,:,3][both].mean()*1000),
                p95_mm=float(np.percentile(delta[:,:,3][both],95)*1000))

def compare_image(a,b,lod,angle):
    size=(480,270)
    out=Image.new('RGB',(size[0]*3,310),'#091321')
    draw=ImageDraw.Draw(out)
    try: font=ImageFont.truetype('DejaVuSans.ttf',17)
    except OSError: font=ImageFont.load_default()
    for i,(label,img) in enumerate([(f'Maillage original  /  {angle}°',a),
                     (f'NRU 016  /  grille {lod} × {lod//2}',b),('Écart RVB amplifié ×4',abs(a-b)*4)]):
        draw.text((i*480+16,10),label,font=font,fill='#d2ebff')
        tile=Image.fromarray(np.uint8(np.clip(img[:,:,:3]*255,0,255)))
        out.paste(tile.resize(size,Image.Resampling.LANCZOS),(i*480,40))
    return out

def main():
    p=argparse.ArgumentParser()
    p.add_argument('--data',type=Path,default=HERE/'orb.npz')
    p.add_argument('--out',type=Path,default=Path('NRU016-results'))
    p.add_argument('--width',type=int,default=1920)
    p.add_argument('--lod',type=int,nargs='+',default=[64,128,256])
    p.add_argument('--views',type=int,default=12)
    a=p.parse_args()
    if a.width%32 or a.width<128 or a.views<4: raise ValueError('resolution/views')
    a.out.mkdir(exist_ok=True,parents=True)
    data=np.load(a.data,allow_pickle=False)
    r=Renderer(data,a.width,a.width*9//16)
    meta=dict(adapter=dict(r.adapter.info),name=str(data['name']),resolution=[r.w,r.h],
              master=int(data['width']),spp=int(data['spp']),sample_grid=r.grid,reference_faces=r.n//3,results=[])
    rows=[]
    for lod in a.lod:
        build=r.build(lod)
        r.camera(0,0)
        for m in (0,1): r.frame(m)
        images=[]
        for j in range(a.views):
            angle=360*j/a.views
            elev=[0,12,30,-15][j%4]
            r.camera(angle,elev)
            pair={}
            for mode in ([1,0] if j%2 else [0,1]):
                ms=r.frame(mode)
                pair[mode]=(ms,r.read())
            (ta,ref),(tb,pred)=pair[0],pair[1]
            rows.append(dict(lod=lod,angle=angle,elevation=elev,ref_ms=ta,nru_ms=tb,**measure(ref,pred)))
            if j in (0,a.views//4,a.views//2): images.append(compare_image(ref,pred,lod,int(angle)))
        sheet=Image.new('RGB',(1440,len(images)*310))
        for i,img in enumerate(images): sheet.paste(img,(0,i*310))
        sheet.save(a.out/f'compare-{lod}.png')
        group=rows[-a.views:]
        item=dict(lod=lod,build_ms=build,worst_iou=min(x['iou'] for x in group))
        for k in ('iou','mae255','depth_mm','p95_mm','ref_ms','nru_ms'):
            item[k]=float((np.median if k.endswith('_ms') else np.mean)([x[k] for x in group]))
        meta['results'].append(item)
        print(item,flush=True)
    (a.out/'report.json').write_text(json.dumps(meta,indent=2),encoding='utf8')
    with (a.out/'poses.csv').open('w',newline='') as f:
        writer=csv.DictWriter(f,fieldnames=rows[0])
        writer.writeheader()
        writer.writerows(rows)

if __name__=='__main__': main()
