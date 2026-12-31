#pragma once
// CSE WARP Vulkan: first raster port uses the exact V17 mesh tessellation rules.
// The source D3D11 renderer remains untouched, enabling image/geometry comparisons.
#include "m3d_engine.h"
#include "m3d_surface_cpu.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_object_draw_spans.h"
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_raster_updates.h"

namespace m3d { namespace vkmesh {

struct GpuVertex { float p[3], n[3], uv[2]; uint32_t material; };

struct TransparentTriangle { GpuVertex v[3]; V center; };

void put(GpuVertex& v,V p,V n,float u,float vv,uint32_t mat) {
    v={{p.x,p.y,p.z},{n.x,n.y,n.z},{u,vv},mat};
}
using surface_cpu::uvScaleForMaterial;

class MeshBuilder {
public:
    static constexpr size_t maxVertexCount=12000000u;
    explicit MeshBuilder(size_t vertexLimit=maxVertexCount):vertexLimit_(vertexLimit){}
    std::vector<GpuVertex> vertices;
    std::vector<ObjectDrawSpan> objectSpans;
    std::vector<TransparentTriangle> transparent;
    // Allocated only for the opt-in Escargot path; the standard mesh stays unchanged.
    std::vector<uint32_t> receiverIds,transparentReceiverIds;
    bool transparentMaterial=false,trackReceiverIds=false,receiverIdMapValid=true;
    bool limitExceeded=false,groundLimitExceeded=false;
    uint32_t activeReceiverId=0;

    static constexpr bool cannotAppendTriangle(size_t opaqueVertexCount,
                                               size_t transparentTriangleCount,
                                               size_t vertexLimit=maxVertexCount) noexcept {
        if(vertexLimit%3u || opaqueVertexCount%3u)return true;
        const size_t maxTriangles=vertexLimit/3u;
        const size_t opaqueTriangles=opaqueVertexCount/3u;
        if(opaqueTriangles>maxTriangles)return true;
        return transparentTriangleCount>=maxTriangles-opaqueTriangles;
    }

    void tri(V a,V b,V c,V na,V nb,V nc,float ua,float va,float ub,float vb,float uc,float vc,uint32_t mat) {
        if(limitExceeded)return;
        if(cannotAppendTriangle(vertices.size(),transparent.size(),vertexLimit_)){
            limitExceeded=true;
            return;
        }
        GpuVertex v[3]{};put(v[0],a,na,ua,va,mat);put(v[1],b,nb,ub,vb,mat);put(v[2],c,nc,uc,vc,mat);
        if(transparentMaterial){
            TransparentTriangle t{};std::copy(v,v+3,t.v);t.center=(a+b+c)/3.f;transparent.push_back(t);
            if(trackReceiverIds)transparentReceiverIds.push_back(activeReceiverId);
        } else {
            vertices.insert(vertices.end(),v,v+3);
            if(trackReceiverIds)receiverIds.insert(receiverIds.end(),3,activeReceiverId);
        }
    }

    void face(V a,V b,V c,V d,V n,uint32_t mat,float uvScale) {
        V ta=surface_cpu::boxUv(a,n,uvScale),tb=surface_cpu::boxUv(b,n,uvScale),tc=surface_cpu::boxUv(c,n,uvScale),td=surface_cpu::boxUv(d,n,uvScale);
        tri(a,b,c,n,n,n,ta.x,ta.y,tb.x,tb.y,tc.x,tc.y,mat);tri(a,c,d,n,n,n,ta.x,ta.y,tc.x,tc.y,td.x,td.y,mat);
    }
    void box(V mn,V mx,uint32_t mat,float uvScale) {
        face({mn.x,mn.y,mn.z},{mn.x,mx.y,mn.z},{mx.x,mx.y,mn.z},{mx.x,mn.y,mn.z},{0,0,-1},mat,uvScale);
        face({mx.x,mn.y,mx.z},{mx.x,mx.y,mx.z},{mn.x,mx.y,mx.z},{mn.x,mn.y,mx.z},{0,0,1},mat,uvScale);
        face({mn.x,mn.y,mx.z},{mn.x,mx.y,mx.z},{mn.x,mx.y,mn.z},{mn.x,mn.y,mn.z},{-1,0,0},mat,uvScale);
        face({mx.x,mn.y,mn.z},{mx.x,mx.y,mn.z},{mx.x,mx.y,mx.z},{mx.x,mn.y,mx.z},{1,0,0},mat,uvScale);
        face({mn.x,mn.y,mx.z},{mn.x,mn.y,mn.z},{mx.x,mn.y,mn.z},{mx.x,mn.y,mx.z},{0,-1,0},mat,uvScale);
        face({mn.x,mx.y,mn.z},{mn.x,mx.y,mx.z},{mx.x,mx.y,mx.z},{mx.x,mx.y,mn.z},{0,1,0},mat,uvScale);
    }
    void roundedBox(V mn,V mx,float radius,uint32_t mat,float uvScale) {
        V center=(mn+mx)*.5f,half=(mx-mn)*.5f;
        radius=std::max(0.f,std::min(radius,std::min({half.x,half.y,half.z})));
        V inner{std::max(0.f,half.x-radius),std::max(0.f,half.y-radius),std::max(0.f,half.z-radius)};
        auto coords=[](float h,float in){
            std::vector<float> out{-h,-in,0.f,in,h};
            std::sort(out.begin(),out.end());
            out.erase(std::unique(out.begin(),out.end(),[](float a,float b){return std::abs(a-b)<1e-6f;}),out.end());
            return out;
        };
        const auto xs=coords(half.x,inner.x),ys=coords(half.y,inner.y),zs=coords(half.z,inner.z);
        auto emitFace=[&](int axis,float sign,const std::vector<float>& u,const std::vector<float>& v){
            auto point=[&](float a,float b){V p=center;if(axis==0){p.x+=sign*half.x;p.y+=a;p.z+=b;}else if(axis==1){p.y+=sign*half.y;p.x+=a;p.z+=b;}else{p.z+=sign*half.z;p.x+=a;p.y+=b;}V q{clampf(p.x,center.x-inner.x,center.x+inner.x),clampf(p.y,center.y-inner.y,center.y+inner.y),clampf(p.z,center.z-inner.z,center.z+inner.z)};V n=norm(p-q);return std::pair<V,V>{q+n*radius,n};};
            for(size_t y=0;y+1<v.size();y++)for(size_t x=0;x+1<u.size();x++){
                auto p00=point(u[x],v[y]),p10=point(u[x+1],v[y]),p11=point(u[x+1],v[y+1]),p01=point(u[x],v[y+1]);
                V uv00=surface_cpu::boxUv(p00.first,p00.second,uvScale),uv10=surface_cpu::boxUv(p10.first,p10.second,uvScale),uv11=surface_cpu::boxUv(p11.first,p11.second,uvScale),uv01=surface_cpu::boxUv(p01.first,p01.second,uvScale);
                tri(p00.first,p10.first,p11.first,p00.second,p10.second,p11.second,uv00.x,uv00.y,uv10.x,uv10.y,uv11.x,uv11.y,mat);
                tri(p00.first,p11.first,p01.first,p00.second,p11.second,p01.second,uv00.x,uv00.y,uv11.x,uv11.y,uv01.x,uv01.y,mat);
            }
        };
        for(float s:{-1.f,1.f}){emitFace(0,s,ys,zs);emitFace(1,s,xs,zs);emitFace(2,s,xs,ys);}
    }
    void ellipsoid(V c,V r,uint32_t mat) {
        const float radius=std::max({std::abs(r.x),std::abs(r.y),std::abs(r.z)});
        const int rings=std::clamp(int(std::lround(8.f+radius*8.f)),8,32),slices=rings*2;
        auto point=[&](int y,int x){float phi=PI*float(y)/rings,theta=2*PI*float(x)/slices;return V{c.x+r.x*std::sin(phi)*std::cos(theta),c.y+r.y*std::cos(phi),c.z+r.z*std::sin(phi)*std::sin(theta)};};
        auto normal=[&](V p){return norm({(p.x-c.x)/std::max(1e-5f,r.x*r.x),(p.y-c.y)/std::max(1e-5f,r.y*r.y),(p.z-c.z)/std::max(1e-5f,r.z*r.z)});};
        for(int y=0;y<rings;y++)for(int x=0;x<slices;x++){
            V p00=point(y,x),p01=point(y,x+1),p10=point(y+1,x),p11=point(y+1,x+1);
            V n00=normal(p00),n01=normal(p01),n10=normal(p10),n11=normal(p11);
            float u0=2.5f*float(x)/slices,u1=2.5f*float(x+1)/slices,v0=2.5f*float(y)/rings,v1=2.5f*float(y+1)/rings;
            tri(p00,p10,p11,n00,n10,n11,u0,v0,u0,v1,u1,v1,mat);
            tri(p00,p11,p01,n00,n11,n01,u0,v0,u1,v1,u1,v0,mat);
        }
    }
    void frustum(V a,V axis,float len,float r0,float r1,uint32_t mat) {
        axis=norm(axis);V ref=std::abs(axis.y)<.9f?V{0,1,0}:V{1,0,0};V u=norm(cross(axis,ref)),v=cross(axis,u);constexpr int slices=12;V b=a+axis*len;
        for(int i=0;i<slices;i++){
            float t0=2*PI*i/slices,t1=2*PI*(i+1)/slices;V d0=u*std::cos(t0)+v*std::sin(t0),d1=u*std::cos(t1)+v*std::sin(t1);
            V p0=a+d0*r0,p1=a+d1*r0,p2=b+d1*r1,p3=b+d0*r1;V n0=norm(d0*len-axis*(r1-r0)),n1=norm(d1*len-axis*(r1-r0));
            tri(p0,p1,p2,n0,n1,n1,float(i)/slices,0,float(i+1)/slices,0,float(i+1)/slices,1,mat);
            tri(p0,p2,p3,n0,n1,n0,float(i)/slices,0,float(i+1)/slices,1,float(i)/slices,1,mat);
            tri(a,p1,p0,axis*-1,axis*-1,axis*-1,0,0,1,0,0,1,mat);tri(b,p3,p2,axis,axis,axis,0,0,0,1,1,1,mat);
        }
    }
    void capsule(V a,V b,float radius,uint32_t mat) {
        V axis=b-a;const float len=length(axis);if(len<1e-6f){ellipsoid(a,{radius,radius,radius},mat);return;}axis=axis/len;
        V ref=std::abs(axis.y)<.9f?V{0,1,0}:V{1,0,0};V u=norm(cross(axis,ref)),v=norm(cross(axis,u));
        constexpr int slices=12,capRings=4;V centers[2]={a,b};
        for(int end=0;end<2;end++){
            for(int ring=0;ring<capRings;ring++){
                float p0=(PI*.5f)*float(ring)/capRings,p1=(PI*.5f)*float(ring+1)/capRings;
                for(int s=0;s<slices;s++){
                    float t0=2*PI*float(s)/slices,t1=2*PI*float(s+1)/slices;
                    V d0=u*std::cos(t0)+v*std::sin(t0),d1=u*std::cos(t1)+v*std::sin(t1);
                    auto point=[&](float phi,V d){float axial=(end?1.f:-1.f)*std::cos(phi);V n=d*std::sin(phi)+axis*axial;return std::pair<V,V>{centers[end]+axis*(axial*radius)+d*(std::sin(phi)*radius),n};};
                    auto p00=point(p0,d0),p01=point(p0,d1),p10=point(p1,d0),p11=point(p1,d1);
                    float u0=float(s)/slices,u1=float(s+1)/slices;float vBase=end?len*.55f:-radius*.55f;float v0=vBase+radius*.55f*float(ring)/capRings,v1=vBase+radius*.55f*float(ring+1)/capRings;
                    tri(p00.first,p10.first,p11.first,p00.second,p10.second,p11.second,u0,v0,u0,v1,u1,v1,mat);
                    tri(p00.first,p11.first,p01.first,p00.second,p11.second,p01.second,u0,v0,u1,v1,u1,v0,mat);
                }
            }
        }
        for(int s=0;s<slices;s++){
            float t0=2*PI*float(s)/slices,t1=2*PI*float(s+1)/slices;V d0=u*std::cos(t0)+v*std::sin(t0),d1=u*std::cos(t1)+v*std::sin(t1);
            V p0=a+d0*radius,p1=a+d1*radius,p2=b+d1*radius,p3=b+d0*radius;
            tri(p0,p1,p2,d0,d1,d1,float(s)/slices,0,float(s+1)/slices,0,float(s+1)/slices,len*.55f,mat);tri(p0,p2,p3,d0,d1,d0,float(s)/slices,0,float(s+1)/slices,len*.55f,float(s)/slices,len*.55f,mat);
        }
    }
    void ground(const Scene& scene) {
        // V18 packs author their ground explicitly. The legacy grid would
        // otherwise span the entire scene, covering pools and consuming the
        // vertex budget even where the authored ground already exists.
        if (scene.finiteGround || scene.obj.empty()) return;
        V mn=scene.obj.front().mn,mx=scene.obj.front().mx;
        for(const Obj& o:scene.obj){
            mn.x=std::min(mn.x,o.mn.x);mn.z=std::min(mn.z,o.mn.z);
            mx.x=std::max(mx.x,o.mx.x);mx.z=std::max(mx.z,o.mx.z);
        }
        const float step=.5f;
        const float x0=std::floor(mn.x-4.f),z0=std::floor(mn.z-4.f);
        const float x1=std::ceil(mx.x+4.f),z1=std::ceil(mx.z+4.f);
        for(float z=z0;z<z1&&!limitExceeded;z+=step)
          for(float x=x0;x<x1&&!limitExceeded;x+=step){
            const uint32_t mat=uint32_t(std::max(0,groundMaterial(scene,{x+step*.5f,0,z+step*.5f})));
            V a{x,0,z},b{x,0,z+step},c{x+step,0,z+step},d{x+step,0,z};
            tri(a,b,c,{0,1,0},{0,1,0},{0,1,0},x*.34f,z*.34f,x*.34f,(z+step)*.34f,(x+step)*.34f,(z+step)*.34f,mat);
            tri(a,c,d,{0,1,0},{0,1,0},{0,1,0},x*.34f,z*.34f,(x+step)*.34f,(z+step)*.34f,(x+step)*.34f,z*.34f,mat);
        }
    }

private:
    size_t vertexLimit_;
};

inline std::vector<GpuVertex> makeFoliageTemplate(int segments,int rings,int leaves){
    MeshBuilder mesh;
    const auto point=[&](int ring,int segment){
        const float latitude=float(ring)*PI/rings;
        const float azimuth=float(segment)*2.f*PI/segments;
        const float ripple=1.f+.075f*std::sin(5.f*azimuth+2.f*latitude)
                             +.055f*std::cos(9.f*azimuth-3.f*latitude)
                             +.04f*std::sin(7.f*latitude+4.f*azimuth);
        const float widest=std::sin(latitude)*ripple;
        return V{widest*std::cos(azimuth),std::cos(latitude),
                 widest*std::sin(azimuth)};
    };
    auto add=[&](V p,V q,V r,V uv0,V uv1,V uv2){
        V n=norm(cross(q-p,r-p));
        if(dot(n,p)<0.f){std::swap(q,r);std::swap(uv1,uv2);n=norm(cross(q-p,r-p));}
        mesh.tri(p,q,r,n,n,n,uv0.x,uv0.y,uv1.x,uv1.y,uv2.x,uv2.y,0);
    };
    for(int ring=0;ring<rings;++ring)for(int segment=0;segment<segments;++segment){
        const V a=point(ring,segment),b=point(ring+1,segment);
        const V c=point(ring+1,segment+1),d=point(ring,segment+1);
        if(ring>0)add(a,b,d,
            {float(segment)/segments,float(ring)/rings},
            {float(segment)/segments,float(ring+1)/rings},
            {float(segment+1)/segments,float(ring)/rings});
        if(ring<rings-1)add(b,c,d,
            {float(segment)/segments,float(ring+1)/rings},
            {float(segment+1)/segments,float(ring+1)/rings},
            {float(segment+1)/segments,float(ring)/rings});
    }
    for(int i=0;i<leaves;++i){
        const float azimuth=float(i)*2.39996323f;
        const float elevation=.35f*std::sin(i*1.731f);
        const float cy=std::sin(elevation),radius=std::cos(elevation);
        const V n=norm({radius*std::cos(azimuth),cy,radius*std::sin(azimuth)});
        const V center=n*.93f;
        const V helper=std::abs(n.y)<.8f?V{0,1,0}:V{1,0,0};
        const V tangent=norm(cross(n,helper));
        const float width=(.12f+.035f*float(i%3))*2.f;
        const float height=width*(1.15f+.20f*float(i%4));
        const V base=center-tangent*(width*.45f);
        const V end=center+tangent*(width*.4f)+V{0,height*.24f,0}+n*(height*.24f);
        const V sides=center+V{0,height*.4f,0};
        mesh.tri(base,sides,end,n,n,n,0,0,.5f,1.f,1,0,0);
    }
    if(mesh.limitExceeded)return {};
    return std::move(mesh.vertices);
}
struct FoliageInstance {float center[3];uint32_t material;float radii[3];float padding;};
static_assert(sizeof(FoliageInstance)==32,"Foliage GPU instance format");
struct BoxInstance {
    float lo[3],uvScale;
    float hi[3];uint32_t material;
    float dimensions[3];uint32_t uvMode;
};
static_assert(sizeof(BoxInstance)==48,"Vulkan and DX11 box instance formats must match");
inline MeshBuilder build(const Scene& scene,std::vector<BoxInstance>* boxes=nullptr,
                         std::vector<FoliageInstance>* canopies=nullptr,
                         bool collectReceiverIds=false,const std::vector<uint8_t>* initialSkip=nullptr,
                         RasterUpdates* updates=nullptr) {
    MeshBuilder mesh;
    mesh.trackReceiverIds=collectReceiverIds;
    if(collectReceiverIds){
        mesh.receiverIdMapValid=scene.escargotReceiverIds.size()==scene.obj.size();
        // Instanced templates have no per-source receiver identity. Expand them
        // only for this opt-in path; the default renderer keeps its fast instances.
        boxes=nullptr;
        canopies=nullptr;
    }
    std::vector<uint8_t> skip;
    if(!collectReceiverIds && initialSkip)skip=*initialSkip;
    if((boxes||canopies)&&skip.empty())skip.assign(scene.obj.size(),0);
    if(boxes) {
        for(const SourceBox& source:scene.sourceBoxes) {
            if(source.triangleCount!=12 || source.material>=scene.mat.size() ||
               scene.mat[source.material].transmissionPercent>0 ||
               size_t(source.firstTriangle)+12>scene.obj.size())continue;
            bool valid=true;
            for(size_t k=source.firstTriangle;k<size_t(source.firstTriangle)+12;k++) {
                if(skip[k] || scene.obj[k].kind!=Kind::Triangle ||
                   uint32_t(scene.obj[k].mat)!=source.material){valid=false;break;}
            }
            if(!valid)continue;
            BoxInstance inst{};
            inst.lo[0]=source.mn.x;inst.lo[1]=source.mn.y;inst.lo[2]=source.mn.z;
            inst.hi[0]=source.mx.x;inst.hi[1]=source.mx.y;inst.hi[2]=source.mx.z;
            inst.dimensions[0]=source.mx.x-source.mn.x;
            inst.dimensions[1]=source.mx.y-source.mn.y;
            inst.dimensions[2]=source.mx.z-source.mn.z;
            inst.material=source.material;
            const auto& name=scene.mat[source.material].name;
            inst.uvMode=(name=="cse_energetik_fresco"||
                         name=="cse_personnage_facade")?2u:1u;
            boxes->push_back(inst);
            for(size_t k=source.firstTriangle;k<size_t(source.firstTriangle)+12;k++)skip[k]=1;
        }
    }
    if(canopies){
        for(const SourceFoliage& source:scene.sourceFoliage){
            const size_t start=source.firstTriangle,end=start+source.triangleCount;
            if(source.triangleCount==0||end>scene.obj.size()||
               source.material>=scene.mat.size()||
               scene.mat[source.material].transmissionPercent>0||
               source.radii.x<=0.f||source.radii.y<=0.f||source.radii.z<=0.f)continue;
            bool valid=true;
            for(size_t k=start;k<end;k++)if(skip[k] || scene.obj[k].kind!=Kind::Triangle ||
                uint32_t(scene.obj[k].mat)!=source.material){valid=false;break;}
            if(!valid)continue;
            FoliageInstance inst{};
            inst.center[0]=source.center.x;inst.center[1]=source.center.y;inst.center[2]=source.center.z;
            inst.radii[0]=source.radii.x;inst.radii[1]=source.radii.y;inst.radii[2]=source.radii.z;
            inst.material=source.material;
            canopies->push_back(inst);
            for(size_t k=start;k<end;k++)skip[k]=1;
        }
    }
    ObjectDrawSpans objectDraws(scene,!collectReceiverIds);
    for(size_t objectIndex=0;objectIndex<scene.obj.size();objectIndex++) {
        objectDraws.before(objectIndex,mesh.vertices.size());
        if(!skip.empty()&&skip[objectIndex])continue;
        mesh.activeReceiverId=collectReceiverIds&&mesh.receiverIdMapValid
            ?scene.escargotReceiverIds[objectIndex]:0u;
        const Obj& o=scene.obj[objectIndex];
        const size_t opaqueBefore=mesh.vertices.size(),glassBefore=mesh.transparent.size();
        const uint32_t m=o.mat;
        const float scale=(o.kind==Kind::Box||o.kind==Kind::RoundBox)?uvScaleForMaterial(scene,m):0.f;
        mesh.transparentMaterial=m<scene.mat.size() && scene.mat[m].transmissionPercent>0;
        switch(o.kind) {
          case Kind::Triangle:
            mesh.tri(o.a,o.b,o.c,o.n0,o.n1,o.n2,
                     o.uv0.x,o.uv0.y,o.uv1.x,o.uv1.y,o.uv2.x,o.uv2.y,m);
            break;
          case Kind::Box:
            if(boxes&&!mesh.transparentMaterial){
                BoxInstance inst{};
                inst.lo[0]=o.mn.x;inst.lo[1]=o.mn.y;inst.lo[2]=o.mn.z;
                inst.hi[0]=o.mx.x;inst.hi[1]=o.mx.y;inst.hi[2]=o.mx.z;
                inst.dimensions[0]=o.mx.x-o.mn.x;
                inst.dimensions[1]=o.mx.y-o.mn.y;
                inst.dimensions[2]=o.mx.z-o.mn.z;
                inst.uvScale=scale;inst.material=m;inst.uvMode=0;
                boxes->push_back(inst);
            }else mesh.box(o.mn,o.mx,m,scale);
            break;
          case Kind::RoundBox: mesh.roundedBox(o.mn,o.mx,o.r,m,scale);break;
          case Kind::Capsule: mesh.capsule(o.a,o.b,o.r,m);break;
          case Kind::Cone: mesh.frustum(o.a,o.n0,o.len,o.r,o.r1,m);break;
          case Kind::Ellipse: mesh.ellipsoid(o.a,o.b,m);break;
        }
        mesh.transparentMaterial=false;
        if(updates)updates->record(objectIndex,opaqueBefore,glassBefore,mesh.vertices.size(),mesh.transparent.size());
        if(mesh.limitExceeded)break;
    }
    mesh.objectSpans=objectDraws.finish(mesh.vertices.size());
    mesh.activeReceiverId=0;
    if(!mesh.limitExceeded) {
        mesh.ground(scene);
        mesh.groundLimitExceeded=mesh.limitExceeded;
    }
    if(collectReceiverIds &&
       (mesh.receiverIds.size()!=mesh.vertices.size() ||
        mesh.transparentReceiverIds.size()!=mesh.transparent.size()))
        mesh.receiverIdMapValid=false;
    return mesh;
}

}} // namespace m3d::vkmesh
