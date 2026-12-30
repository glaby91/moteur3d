"""Generate shared, indexed meshes and a WARP 18 object-scene overlay."""
import hashlib, json, math
from pathlib import Path
import numpy as np
from motion import tier_transform, leaf_transform

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'warp18'
SPEC=json.loads((ROOT/'physics/motion.json').read_text())
PLACES=json.loads((ROOT/'physics/placements.json').read_text())['positions']

def unit(v):
    v=np.asarray(v,dtype=float);return v/np.linalg.norm(v)

class Mesh:
    def __init__(self):self.v=[];self.f=[]
    def vertex(self,p):self.v.append(list(p));return len(self.v)-1
    def face(self,a,b,c):self.f.append((a,b,c))
    def cylinder(self,center,axis,r,depth,segments=32,bevel=.004):
        axis=unit(axis);center=np.asarray(center,dtype=float)
        helper=np.array([1.,0,0]) if abs(axis[0])<.8 else np.array([0.,1.,0])
        u=unit(np.cross(helper,axis));v=np.cross(axis,u)
        b=min(bevel,r*.4,depth*.24)
        profile=[(-depth/2,r-b),(-depth/2+b,r),(depth/2-b,r),(depth/2,r-b)]
        rings=[]
        for h,rad in profile:
            rings.append([self.vertex(center+axis*h+rad*(u*math.cos(math.tau*j/segments)+
                v*math.sin(math.tau*j/segments))) for j in range(segments)])
        for ra,rb in zip(rings,rings[1:]):
            for j in range(segments):
                k=(j+1)%segments;self.face(ra[j],ra[k],rb[k]);self.face(ra[j],rb[k],rb[j])
        for h,rad,reverse in [(-depth/2,r-b,True),(depth/2,r-b,False)]:
            c=self.vertex(center+axis*h)
            ring=[self.vertex(center+axis*h+rad*(u*math.cos(math.tau*j/segments)+v*math.sin(math.tau*j/segments))) for j in range(segments)]
            for j in range(segments):
                k=(j+1)%segments
                self.face(c,ring[k],ring[j]) if reverse else self.face(c,ring[j],ring[k])
    def serialize(self,name):
        v=np.asarray(self.v,dtype=float);f=np.asarray(self.f,dtype=np.int64)
        normals=np.zeros_like(v)
        cross=np.cross(v[f[:,1]]-v[f[:,0]],v[f[:,2]]-v[f[:,0]])
        for i in range(3):np.add.at(normals,f[:,i],cross)
        lengths=np.linalg.norm(normals,axis=1)
        if np.any(lengths<1.e-14):raise ValueError('Degenerate normal '+name)
        normals/=lengths[:,None]
        # Blender Z-up to WARP Y-up, a rotation with positive determinant.
        v=v[:,[0,2,1]]*np.array([1,1,-1])
        normals=normals[:,[0,2,1]]*np.array([1,1,-1])
        verts=np.column_stack((v,normals,np.zeros((len(v),2))))
        return {'schema':'warp.mesh/1','id':name,'vertices':np.round(verts,8).tolist(),'indices':f.reshape(-1).tolist()}

def centerline(u):
    return np.array([.91*math.sin(math.pi*.83*u)+.14*u,
        .10*math.sin(math.pi*u)**2+.07*math.sin(math.tau*u)*math.sin(math.pi*u),
        2.415*(.78*u+.22*u**1.4)])

def surface(u,theta):
    c=centerline(u);eps=1.e-5
    t=unit(centerline(min(1.,u+eps))-centerline(max(0.,u-eps)))
    n=unit([t[2],0,-t[0]]);b=np.cross(t,n)
    phi=math.radians(-23+60*u)
    w=n*math.cos(phi)+b*math.sin(phi);d=np.cross(t,w)
    shape=max(0.,math.sin(math.pi*u))
    width=.56*shape**.8*(.75+.40*u)
    return c+w*(width*.5*math.cos(theta))+d*(.0175*math.sqrt(shape)*math.sin(theta)+
        .025*shape*math.sin(theta)**2)

def blade(longitudinal=96,sides=24):
    m=Mesh();start=m.vertex(surface(0.,0.));rings=[]
    for i in range(1,longitudinal):
        rings.append([m.vertex(surface(i/longitudinal,math.tau*j/sides)) for j in range(sides)])
    tip=m.vertex(surface(1.,0.))
    for j in range(sides):
        k=(j+1)%sides;m.face(start,rings[0][k],rings[0][j])
    for a,b in zip(rings,rings[1:]):
        for j in range(sides):
            k=(j+1)%sides;m.face(a[j],a[k],b[k]);m.face(a[j],b[k],b[j])
    for j in range(sides):
        k=(j+1)%sides;m.face(rings[-1][j],rings[-1][k],tip)
    return m

def fit_leaf(mesh):
    raw=np.asarray(mesh.v)
    angles=np.linspace(-math.radians(4),math.radians(4),129)
    co=np.cos(angles)[:,None];si=np.sin(angles)[:,None]
    def calculate(s,zscale):
        x=raw[:,0]*s;y=raw[:,1]*s;z=raw[:,2]*zscale
        xr=x*co+z*si;zr=-x*si+z*co
        return float(np.sqrt((.34*s+xr)**2+y*y).max()),float(zr.max())
    def zfit(s):
        lo,hi=.5,1.5
        for _ in range(42):
            mid=(lo+hi)*.5
            if calculate(s,mid)[1]>8.-SPEC['rootHeights'][-1]:hi=mid
            else:lo=mid
        return (lo+hi)*.5
    lo,hi=.1,3.
    for _ in range(42):
        mid=(lo+hi)*.5
        if calculate(mid,zfit(mid))[0]>1.495:hi=mid
        else:lo=mid
    s=(lo+hi)*.5;zs=zfit(s)
    mesh.v=(raw*np.array([s,s,zs])).tolist()
    return .34*s,{'horizontalScale':s,'verticalScale':zs,
                   'radiusEnvelope':calculate(s,zs)[0],
                   'heightEnvelope':calculate(s,zs)[1]+SPEC['rootHeights'][-1]}

def hardware(rp):
    stone=Mesh();dark=Mesh();chrome=Mesh()
    stone.cylinder((0,0,.15),(0,0,1),1.35,.30,96,.035)
    dark.cylinder((0,0,.325),(0,0,1),.29,.06,64,.009)
    dark.cylinder((0,0,4.0),(0,0,1),.092,7.36,48,.009)
    chrome.cylinder((0,0,.365),(0,0,1),.23,.035,64,.005)
    chrome.cylinder((0,0,7.71),(0,0,1),.098,.025,48,.003)
    for j in range(8):
        a=math.tau*j/8
        chrome.cylinder((.255*math.cos(a),.255*math.sin(a),.365),(0,0,1),.022,.035,6,.002)
    stage_dark=Mesh();stage_chrome=Mesh()
    stage_dark.cylinder((0,0,0),(0,0,1),.165,.32,48,.009)
    for z in [-.15,.15]:
        stage_chrome.cylinder((0,0,z),(0,0,1),.18,.026,48,.004)
    for j in range(4):
        a=math.tau*j/4
        radial=np.array([math.cos(a),math.sin(a),0])
        tangent=np.array([-math.sin(a),math.cos(a),0])
        stage_dark.cylinder(radial*(rp*.55),radial,.051,rp*.92,24,.005)
        pivot=radial*rp
        stage_chrome.cylinder(pivot,tangent,.09,.19,32,.008)
        for side in (-1,1):
            stage_dark.cylinder(pivot+tangent*(side*.102),tangent,.055,.025,24,.004)
            stage_chrome.cylinder(pivot+tangent*(side*.12),tangent,.031,.023,6,.002)
    return stone,dark,chrome,stage_dark,stage_chrome

def write(path,obj):
    path.parent.mkdir(parents=True,exist_ok=True)
    path.write_text(json.dumps(obj,separators=(',',':'),ensure_ascii=False)+'\n')

def main():
    leaf=blade();rp,envelope=fit_leaf(leaf)
    meshes=hardware(rp)+ (leaf,)
    names=['stone','mast','trim','rotor','bearings','leaf']
    records=[]
    for name,m in zip(names,meshes):
        ident='kinetic.mesh.'+name
        p=OUT/'meshes'/f'{name}.json';write(p,m.serialize(ident))
        records.append({'id':ident,'uri':str(p.relative_to(OUT)),'sha256':hashlib.sha256(p.read_bytes()).hexdigest()})
    materials=[]
    specs=[('stone',[.34,.32,.30,1],.05,.65),('dark',[.10,.12,.14,1],.85,.22),
           ('chrome',[.82,.86,.90,1],.98,.035)]
    for name,color,metal,rough in specs:
        ident='kinetic.mat.'+name
        p=OUT/'materials'/f'{name}.json'
        write(p,{'schema':'warp.material/1','id':ident,'baseColor':color,'metallic':metal,
                 'roughness':rough,'transmission':0,'refractiveIndex':1.5,'opticalMirror':name=='chrome'})
        materials.append({'id':ident,'uri':str(p.relative_to(OUT)),
                          'sha256':hashlib.sha256(p.read_bytes()).hexdigest()})
    write(OUT/'scene-resources.json',{'schema':'warp.resource-pack/1',
          'resources':{'meshes':records,'materials':materials,'textures':[]}})
    def part(name,mesh,mat):
        return {'id':name,'mesh':'kinetic.mesh.'+mesh,'materialSlot':mat}
    assets=[
        {'id':'kinetic.asset.base','parts':[part('stone','stone','stone'),part('mast','mast','dark'),
            part('trim','trim','chrome')],'materials':{n:'kinetic.mat.'+n for n in ['stone','dark','chrome']}},
        {'id':'kinetic.asset.rotor','parts':[part('rotor','rotor','dark'),part('bearings','bearings','chrome')],
            'materials':{n:'kinetic.mat.'+n for n in ['dark','chrome']}},
        {'id':'kinetic.asset.leaf','parts':[part('leaf','leaf','chrome')],
            'materials':{'chrome':'kinetic.mat.chrome'}}]
    instances=[];tracks=[]
    def track(ident,axis,amp,period,phase):
        tracks.append({'type':'rotation','instance':ident,'axisLocal':axis,'amplitudeDegrees':amp,
            'periodSeconds':period,'phaseDegrees':phase,'control':'Sculptures · lecture/pause'})
    for num,(x,y,z) in enumerate(PLACES,1):
        prefix=f'kinetic.{num:02d}'
        base=prefix+'.base'
        instances.append({'id':base,'asset':'kinetic.asset.base','transform':{
            'translation':[x,y,z],'rotation':[0,0,0,1],'scale':[1,1,1]}})
        for t in range(4):
            rotor=prefix+f'.tier.{t}'
            instances.append({'id':rotor,'asset':'kinetic.asset.rotor','parent':base,
                              'transform':tier_transform(SPEC,t,0)})
            track(rotor,[0,1,0],SPEC['tierAmplitudeDegrees'][t],SPEC['tierPeriods'][t],0)
            for k in range(4):
                i=t*4+k; ident=prefix+f'.leaf.{i:02d}'
                instances.append({'id':ident,'asset':'kinetic.asset.leaf','parent':rotor,
                                  'transform':leaf_transform(SPEC,i,0,rp)})
                period=SPEC['leafPeriodBase']+(i%5)*SPEC['leafPeriodStep']+t*SPEC['leafPeriodTierStep']
                track(ident,[0,0,-1],SPEC['leafAmplitudeDegrees'],period,360*i/16)
    scene={'schema':'warp.object-scene/1','sceneId':'kinetic-plaza-overlay','revision':'18.056-study-1',
        'assets':assets,'instances':instances,'extensions':[{'id':'warp.scene-script','version':'1.0',
        'requires':[],'data':{'rules':[],'actors':tracks}}]}
    write(OUT/'scene.json',scene)
    counts={n:len(m.f) for n,m in zip(names,meshes)}
    per=counts['stone']+counts['mast']+counts['trim']+4*(counts['rotor']+counts['bearings'])+16*counts['leaf']
    report={'units':'m','meshTriangles':counts,'uniqueTriangles':sum(counts.values()),
        'trianglesPerSculpture':per,'trianglesForThree':3*per,'instances':len(instances),
        'rotationTracks':len(tracks),'pivotRadius':rp,**envelope}
    write(ROOT/'qa/model_report.json',report)
    print(json.dumps(report,indent=2))

if __name__=='__main__':main()
