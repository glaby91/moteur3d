#pragma once
// 1985 Render: portable software scanline backend for actual WARP geometry.
// DDA prototype is unsuitable for arbitrary overlapping floors/ceilings.
// Perspective-correct UV in blocks; no rays, shadow construction or PBR.
#include "../moteur3d_v17_render.h"
#include "retro1985_bits.h"
#include "retro1985_scene.h"
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <cstdlib>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <vector>
namespace cse::v17render::retro1985 {
struct Vertex {float x,y,z,u,v;};
struct Screen {float x,y,q,u,v;};
inline Vertex mix(Vertex a,Vertex b,float t){return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t,a.u+(b.u-a.u)*t,a.v+(b.v-a.v)*t};}
inline Screen mix(Screen a,Screen b,float t){return {a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.q+(b.q-a.q)*t,a.u+(b.u-a.u)*t,a.v+(b.v-a.v)*t};}
namespace bits=cse::retro1985;
struct Tile {std::size_t offset=0;unsigned side=0,shift=0;};
struct TextureBank {
    std::weak_ptr<scenecompat::Runtime> owner;
    std::uint64_t revision=0;
    QString root;
    std::size_t budget=0;
    std::vector<Tile> tiles;
    std::vector<std::uint32_t> pixels;
    unsigned colorFiles=0,lightFiles=0;
    unsigned badFiles=0;
    bool same(const Request& req,const QString& dir,std::size_t bytes)const{
        return req.scene->renderScene.gpuCacheIdentity!=0 &&
            owner.lock()==req.scene && revision==req.scene->renderScene.gpuCacheRevision &&
            root==dir && budget==bytes;
    }
};
inline QImage readMap(const QString& root,const QString& name,unsigned side,unsigned& bad){
    if(root.isEmpty())return {};
    const QFileInfo file(QDir(root).filePath("textures/1985/"+name+".bmp"));
    if(!file.exists())return {};
    const QString canonical=QFileInfo(root).canonicalFilePath();
    const QString path=file.canonicalFilePath();
    if(canonical.isEmpty()||!path.startsWith(canonical+"/")){++bad;return {};}
    QImageReader reader(path,"bmp");
    const auto size=reader.size();
    if(!size.isValid()||size.width()>4096||size.height()>4096){++bad;return {};}
    reader.setScaledSize(QSize(int(side),int(side)));
    auto image=reader.read();
    if(image.isNull()){++bad;return {};}
    if(image.width()!=int(side)||image.height()!=int(side))
        image=image.scaled(int(side),int(side),Qt::IgnoreAspectRatio,Qt::SmoothTransformation);
    return image.convertToFormat(QImage::Format_RGB32);
}
inline const TextureBank& prepareTextures(const Request& req){
    static thread_local TextureBank bank;
    const auto& scene=req.scene->renderScene;
    const QString root=req.sceneDatabase?req.sceneDatabase->rootPath:QString{};
    const std::size_t budget=qEnvironmentVariableIntValue("M3D_1985_32K")==1?32768u:0u;
    if(bank.same(req,root,budget))return bank;
    bank=TextureBank{};
    bank.owner=req.scene;bank.revision=scene.gpuCacheRevision;bank.root=root;bank.budget=budget;
    const unsigned smallSide=budget?bits::sideFor(scene.mat.size(),budget-sizeof(bits::Masks),sizeof(Tile)):0u;
    if(budget&&!smallSide)return bank;
    bank.tiles.resize(scene.mat.size());
    for(std::size_t m=0;m<scene.mat.size();++m){
        const auto& mat=scene.mat[m];auto& tile=bank.tiles[m];
        // Normal mode reuses original mip chains directly unless a BMP override exists.
        unsigned side=smallSide?smallSide:256u;
        if(!budget&&!mat.colorMip.empty())side=std::clamp(mat.colorMip.front().size,1u,2048u);
        if(side&(side-1u))side=256u;
        QString name=QString::fromStdString(mat.name);
        // No arbitrary paths: sidecar names are material IDs only.
        bool validName=!name.isEmpty();
        for(const auto ch:name)
            if(!((ch>=QLatin1Char('a')&&ch<=QLatin1Char('z'))||
                 (ch>=QLatin1Char('A')&&ch<=QLatin1Char('Z'))||
                 (ch>=QLatin1Char('0')&&ch<=QLatin1Char('9'))||
                 ch==QLatin1Char('_')||ch==QLatin1Char('-')))validName=false;
        QImage rgb,light;
        if(validName){rgb=readMap(root,name+"_RGB",side,bank.badFiles);
            light=readMap(root,name+"_LIGHT",side,bank.badFiles);}
        if(!rgb.isNull())++bank.colorFiles;
        if(!light.isNull())++bank.lightFiles;
        if(!budget&&rgb.isNull()&&light.isNull())continue;
        tile={bank.pixels.size(),side,bits::shiftFor(side)};
        bank.pixels.resize(tile.offset+std::size_t(side)*side);
        const m3d::ColorLevel* tex=nullptr;
        for(const auto& l:mat.colorMip){
            if(l.size&&l.p.size()==std::size_t(l.size)*l.size){tex=&l;if(l.size<=side)break;}
        }
        for(unsigned y=0;y<side;++y)for(unsigned x=0;x<side;++x){
            std::uint32_t color=0xff888888u;
            if(!rgb.isNull())color=rgb.pixel(int(x),int(y));
            else if(tex)color=tex->p[std::size_t(y*tex->size/side)*tex->size+x*tex->size/side];
            const unsigned coefficient=light.isNull()?255u:unsigned(qGray(light.pixel(int(x),int(y))));
            bank.pixels[tile.offset+std::size_t(y)*side+x]=bits::lit(color,std::uint8_t(coefficient));
        }
    }
    return bank;
}
inline BackendResult render(const Request& req,const m3d::Camera& cam){
    BackendResult out;
    const auto start=std::chrono::steady_clock::now();
    const int w=req.width,h=req.height;
    if(w<=0||h<=0||w>8192||h>8192||!req.scene||!req.serial||
       !std::isfinite(cam.tanHalf)||cam.tanHalf<=0||!std::isfinite(cam.aspect)||cam.aspect<=0){
        out.reason=L"1985 Render: invalid camera or dimensions";return out;
    }
    const auto& scene=req.scene->renderScene;
    const float fx=w*.5f/(cam.tanHalf*cam.aspect),fy=h*.5f/cam.tanHalf;
    if(!std::isfinite(fx)||!std::isfinite(fy)){out.reason=L"1985 Render: invalid projection";return out;}
    const size_t count=size_t(w)*h;
    out.pixels.assign(count,0xff738ba3u);
    static thread_local std::vector<float> depth;
    depth.assign(count,0.f);
    auto vertex=[&](m3d::V p,m3d::V uv){const auto d=p-cam.eye;return Vertex{m3d::dot(d,cam.r),m3d::dot(d,cam.u),m3d::dot(d,cam.f),uv.x,uv.y};};
    auto project=[&](Vertex a){const float q=1.f/a.z;return Screen{w*.5f+fx*a.x*q,h*.5f-fy*a.y*q,q,a.u*q,a.v*q};};
    const auto clearEnd=std::chrono::steady_clock::now();
    const auto& bank=prepareTextures(req);
    const auto textureEnd=std::chrono::steady_clock::now();
    std::size_t spans=0,coveredBlocks=0;
    const bool reference=qEnvironmentVariableIntValue("M3D_1985_REFERENCE")==1;
    const int strength=std::clamp(qEnvironmentVariableIsSet("M3D_1985_XOR_BITS")?
        qEnvironmentVariableIntValue("M3D_1985_XOR_BITS"):2,0,4);
    const bits::Masks masks{unsigned(strength)};
    const unsigned phase=qEnvironmentVariableIntValue("M3D_1985_XOR_ANIMATE")==1?
        unsigned(req.generation):0u;
    constexpr float nearZ=.05f;
    scene25d::Prepared* prepared=nullptr;
    const auto sceneStart=std::chrono::steady_clock::now();
    if(!reference&&qEnvironmentVariableIntValue("M3D_1985_LEGACY_GEOMETRY")!=1){
        auto& candidate=scene25d::acquire(req);
        if(candidate.valid)prepared=&candidate;
    }
    const auto sceneEnd=std::chrono::steady_clock::now();
    if(req.serial->load(std::memory_order_relaxed)!=req.generation){out.cancelled=true;return out;}
    const float tx=cam.tanHalf*cam.aspect,ty=cam.tanHalf;
    const std::array<m3d::V,5> normals{{cam.f,cam.f*tx+cam.r,cam.f*tx-cam.r,
        cam.f*ty+cam.u,cam.f*ty-cam.u}};
    std::array<float,5> constants{};
    for(unsigned i=0;i<5;++i)constants[i]=m3d::dot(normals[i],cam.eye)+(i==0?nearZ:0.f);
    auto inView=[&](m3d::V lo,m3d::V hi){
        for(unsigned i=0;i<5;++i){
            const auto n=normals[i];
            const m3d::V corner{n.x>=0?hi.x:lo.x,n.y>=0?hi.y:lo.y,n.z>=0?hi.z:lo.z};
            const float a=m3d::dot(n,corner),b=constants[i];
            if(a<b-(.0001f+.000004f*(std::abs(a)+std::abs(b))))return false;
        }
        return true;
    };
    static thread_local std::vector<std::size_t> activeGroups;
    activeGroups.clear();
    std::size_t emptyGroups=0;
    if(prepared)for(std::size_t i=0;i<prepared->groups.size();++i){
        const auto& g=prepared->groups[i];
        if(!inView(g.lo,g.hi))continue;
        // Exact projected bounding box test for tiny distant objects.
        // Never skip an object crossing the near plane.
        const auto center=(g.lo+g.hi)*.5f,half=(g.hi-g.lo)*.5f;
        const float z=m3d::dot(center-cam.eye,cam.f),radius=m3d::length(half);
        if(z>radius+nearZ&&2.f*radius*std::max(fx,fy)/(z-radius)<2.f){
            float minX=std::numeric_limits<float>::infinity(),minY=minX,maxX=-minX,maxY=-minX;
            for(unsigned k=0;k<8;++k){
                const m3d::V p{(k&1)?g.hi.x:g.lo.x,(k&2)?g.hi.y:g.lo.y,(k&4)?g.hi.z:g.lo.z};
                const auto a=project(vertex(p,{}));
                minX=std::min(minX,a.x);maxX=std::max(maxX,a.x);
                minY=std::min(minY,a.y);maxY=std::max(maxY,a.y);
            }
            const auto pixel=[](float v,int limit){return int(std::ceil(std::clamp(v-.5f,0.f,float(limit))));};
            if(std::isfinite(minX)&&std::isfinite(maxX)&&std::isfinite(minY)&&std::isfinite(maxY)&&
               (pixel(minX,w)>=pixel(maxX,w)||pixel(minY,h)>=pixel(maxY,h))){++emptyGroups;continue;}
        }
        activeGroups.push_back(i);
    }
    // Reuse the scene's existing BVH only as a conservative visibility
    // filter. The original primitive order is restored for equal-depth ties.
    // A one-bit visibility mask avoids sorting millions of primitive IDs.
    // Scan original order for stable depth ties and sequential geometry reads.
    static thread_local std::vector<std::uint64_t> visible;
    struct TreeTask {int id;unsigned planes;};
    static thread_local std::vector<TreeTask> stack;
    stack.clear();
    std::size_t visibleCount=0;
    bool useTree=!prepared&&!reference&&scene.root>=0&&std::size_t(scene.root)<scene.node.size()&&
        scene.order.size()==scene.obj.size()&&scene.gpuCacheIdentity!=0;
    if(useTree){
        visible.assign((scene.obj.size()+63u)/64u,0);
        stack.push_back({scene.root,31u});
        std::size_t visits=0;
        while(!stack.empty()){
            if((visits&1023u)==0&&req.serial->load(std::memory_order_relaxed)!=req.generation){out.cancelled=true;return out;}
            const auto task=stack.back();stack.pop_back();
            const int id=task.id;
            unsigned planes=task.planes;
            if(++visits>scene.node.size()||id<0||std::size_t(id)>=scene.node.size()){useTree=false;break;}
            const auto& node=scene.node[std::size_t(id)];
            bool outside=false;
            for(unsigned i=0;i<5;++i){
                if(!(planes&(1u<<i)))continue;
                const auto n=normals[i];
                const m3d::V corner{n.x>=0?node.mx.x:node.mn.x,n.y>=0?node.mx.y:node.mn.y,n.z>=0?node.mx.z:node.mn.z};
                const float a=m3d::dot(n,corner),b=constants[i];
                // Floating-point margin keeps grazing boxes conservative.
                if(a<b-(.0001f+.000004f*(std::abs(a)+std::abs(b)))){outside=true;break;}
                const m3d::V opposite{n.x>=0?node.mn.x:node.mx.x,n.y>=0?node.mn.y:node.mx.y,n.z>=0?node.mn.z:node.mx.z};
                const float lo=m3d::dot(n,opposite);
                if(lo>b+(.0001f+.000004f*(std::abs(lo)+std::abs(b))))planes&=~(1u<<i);
            }
            if(outside){continue;}
            if(node.count>0){
                if(node.start<0||std::size_t(node.start)>scene.order.size()||
                   std::size_t(node.count)>scene.order.size()-std::size_t(node.start)){useTree=false;break;}
                for(int i=0;i<node.count;++i){
                    const auto primitive=scene.order[std::size_t(node.start)+i];
                    if(primitive>=scene.obj.size()){useTree=false;break;}
                    auto& word=visible[primitive>>6u];
                    const std::uint64_t bit=std::uint64_t(1)<<(primitive&63u);
                    if(!(word&bit)){word|=bit;++visibleCount;}
                }
                if(!useTree)break;
            }else{
                stack.push_back({node.left,planes});stack.push_back({node.right,planes});
            }
        }
    }
    const auto cullEnd=std::chrono::steady_clock::now();
    std::size_t candidates=prepared?0:(useTree?visibleCount:scene.obj.size());
    std::size_t subpixelRejected=0,cardDraws=0,quadDraws=0;
    double bakeMs=0;
    const bool allowCards=qEnvironmentVariableIntValue("M3D_1985_NO_CARDS")!=1;
    const std::size_t groupCount=prepared?activeGroups.size():1u;
    for(std::size_t groupIndex=0;groupIndex<groupCount;++groupIndex){
      scene25d::Group* group=prepared?&prepared->groups[activeGroups[groupIndex]]:nullptr;
      const scene25d::Card* card=nullptr;
      std::array<m3d::V,4> cardCorners{};
      if(group&&group->cardEligible&&allowCards){
        const auto center=(group->lo+group->hi)*.5f,half=(group->hi-group->lo)*.5f;
        const auto delta=center-cam.eye;
        const float z=m3d::dot(delta,cam.f),radius=m3d::length(half);
        const auto toEye=cam.eye-center;
        const float horizontal=std::sqrt(toEye.x*toEye.x+toEye.z*toEye.z);
        // Keep real geometry close up, at steep viewing angles, and for
        // large projected silhouettes. No arbitrary triangle dropping.
        const float projected=z>radius+.1f?2.f*radius*std::max(fx,fy)/(z-radius):std::numeric_limits<float>::infinity();
        if(z>radius+.1f&&horizontal>radius*2.5f&&std::abs(toEye.y)<horizontal*.45f&&projected<=128.f){
            const unsigned dir=scene25d::direction(toEye);
            const auto basis=scene25d::view(dir);
            const float rx=std::abs(basis.r.x)*half.x+std::abs(basis.r.z)*half.z;
            // The chosen baked view faces the observer horizontally;
            // this avoids the narrow, edge-on silhouette of a fixed card.
            const m3d::V right{toEye.z/horizontal*rx,0,-toEye.x/horizontal*rx};
            const m3d::V up{0,half.y,0};
            const auto& existing=group->cards[dir];
            const unsigned requested=scene25d::cardResolution(projected);
            const bool cached=!existing.pixels.empty()&&existing.side>=requested;
            const std::size_t oldBytes=existing.pixels.size()*sizeof(std::uint32_t);
            const std::size_t newBytes=std::size_t(requested)*requested*sizeof(std::uint32_t);
            // Bound the extra texture cache, while allowing upgrades as the camera approaches.
            if(cached||prepared->cachedCardBytes-oldBytes+newBytes<=32u*1024u*1024u){
                const auto t=std::chrono::steady_clock::now();
                card=&scene25d::bake(*group,scene,dir,requested);
                if(!cached)prepared->cachedCardBytes=prepared->cachedCardBytes-oldBytes+card->pixels.size()*sizeof(std::uint32_t);
                bakeMs+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count();
                cardCorners={center-right+up,center+right+up,center+right-up,center-right-up};
                if(card->usable)++cardDraws;else card=nullptr;
            }
        }
      }
      const std::size_t begin=group?group->first:0,end=group?(card?begin+1:begin+group->count):scene.obj.size();
      if(group)candidates+=end-begin;
      for(std::size_t faceIndex=begin;faceIndex<end;++faceIndex){
        if((faceIndex&1023u)==0&&req.serial->load(std::memory_order_relaxed)!=req.generation){out.cancelled=true;return out;}
        const std::size_t index=group?prepared->faces[faceIndex].first:faceIndex;
        if(useTree&&!(visible[index>>6u]&(std::uint64_t(1)<<(index&63u))))continue;
        const auto& o=scene.obj[index];
        const bool quad=card||(group&&prepared->faces[faceIndex].quad);
        if(quad&&!card)++quadDraws;
        if(o.kind!=m3d::Kind::Triangle)continue;
        // Transparent surfaces are omitted in this initial opaque backend.
        const Tile* tile=nullptr;
        if(!card&&size_t(o.mat)<scene.mat.size()){
            if(scene.mat[o.mat].transmissionPercent>=50)continue;
            if(size_t(o.mat)<bank.tiles.size()&&bank.tiles[o.mat].side)tile=&bank.tiles[o.mat];
        }
        unsigned side=tile?tile->side:1u,shift=tile?tile->shift:0u;
        const auto* texels=tile?bank.pixels.data()+tile->offset:nullptr;
        const unsigned seed=unsigned(o.mat)^phase;
        std::array<Vertex,4> src{{vertex(o.a,o.uv0),vertex(o.b,o.uv1),vertex(o.c,o.uv2),{}}};
        const int sourceN=quad?4:3;
        if(card){
            side=card->side;shift=bits::shiftFor(side);texels=card->pixels.data();
            src={vertex(cardCorners[0],{0,0,0}),vertex(cardCorners[1],{1,0,0}),
                 vertex(cardCorners[2],{1,1,0}),vertex(cardCorners[3],{0,1,0})};
        }else if(quad)src[3]=vertex(scene.obj[index+1].c,scene.obj[index+1].uv2);
        bool valid=true;for(int i=0;i<sourceN;++i){const auto& a=src[i];valid=valid&&std::isfinite(a.x)&&std::isfinite(a.y)&&std::isfinite(a.z)&&std::isfinite(a.u)&&std::isfinite(a.v);}
        if(!valid)continue;
        std::array<Vertex,5> clipped{};int n=0;
        if(!reference){
            unsigned common=31u;
            for(int i=0;i<sourceN;++i){const auto& a=src[i];
                const float bx=a.z*cam.tanHalf*cam.aspect,by=a.z*cam.tanHalf;
                const float margin=.0001f+.000004f*(std::abs(a.x)+std::abs(a.y)+std::abs(bx)+std::abs(by));
                const unsigned code=(a.z<nearZ?16u:0u)|
                    (a.x< -bx-margin?1u:0u)|(a.x>bx+margin?2u:0u)|(a.y< -by-margin?4u:0u)|(a.y>by+margin?8u:0u);
                common&=code;
            }
            if(common){continue;}
        }
        if(!reference&&src[0].z>=nearZ&&src[1].z>=nearZ&&src[2].z>=nearZ&&(!quad||src[3].z>=nearZ)){
            for(int i=0;i<sourceN;++i)clipped[i]=src[i];n=sourceN;
        }else for(int i=0;i<sourceN;++i){const auto a=src[i],b=src[(i+1)%sourceN];const bool ai=a.z>=nearZ,bi=b.z>=nearZ;
            if(ai)clipped[n++]=a;
            if(ai!=bi){auto p=mix(a,b,(nearZ-a.z)/(b.z-a.z));p.z=nearZ;clipped[n++]=p;}
        }
        if(n<3)continue;
        std::array<Screen,5> p{};for(int i=0;i<n;++i)p[i]=project(clipped[i]);
        float ymin=p[0].y,ymax=p[0].y,xmin=p[0].x,xmax=p[0].x;valid=true;
        for(int i=0;i<n;++i){valid=valid&&std::isfinite(p[i].x)&&std::isfinite(p[i].y);ymin=std::min(ymin,p[i].y);ymax=std::max(ymax,p[i].y);xmin=std::min(xmin,p[i].x);xmax=std::max(xmax,p[i].x);}
        if(!valid||ymax<=0||ymin>=h||xmax<=0||xmin>=w){continue;}
        const int first=int(std::ceil(std::clamp(ymin-.5f,0.f,float(h)))),last=int(std::ceil(std::clamp(ymax-.5f,0.f,float(h))));
        if(first>=last){++subpixelRejected;continue;}
        if(!reference){
            const int left=int(std::ceil(std::clamp(xmin-.5f,0.f,float(w))));
            const int right=int(std::ceil(std::clamp(xmax-.5f,0.f,float(w))));
            if(left>=right){++subpixelRejected;continue;}
        }
        if(!card&&!tile&&size_t(o.mat)<scene.mat.size()){
            const auto& mat=scene.mat[o.mat];
            // Projected UV gradients estimate texels per pixel. Preserve artwork
            // at its source tier; ordinary surfaces select an existing mip.
            float footprint=0.f;
            const float dx1=p[1].x-p[0].x,dy1=p[1].y-p[0].y;
            const float dx2=p[2].x-p[0].x,dy2=p[2].y-p[0].y;
            const float det=dx1*dy2-dx2*dy1;
            if(std::abs(det)>1.e-6f){
                const float u0=clipped[0].u,v0=clipped[0].v;
                const float ua=clipped[1].u-u0,ub=clipped[2].u-u0;
                const float va=clipped[1].v-v0,vb=clipped[2].v-v0;
                const float inv=1.f/det;
                footprint=std::max({std::abs((ua*dy2-ub*dy1)*inv),std::abs((ub*dx1-ua*dx2)*inv),std::abs((va*dy2-vb*dy1)*inv),std::abs((vb*dx1-va*dx2)*inv)});
            }
            const m3d::ColorLevel* chosen=nullptr;
            for(const auto& l:mat.colorMip){
                if(!l.size||(l.size&(l.size-1u))||l.p.size()!=std::size_t(l.size)*l.size)continue;
                chosen=&l;
                if(mat.imageAlbedo||mat.preserveTextureDetail||!std::isfinite(footprint)||footprint*l.size<=1.5f)break;
            }
            if(chosen){side=chosen->size;shift=bits::shiftFor(side);texels=chosen->p.data();}
        }

        struct Edge {Screen a,b;float inv;};
        std::array<Edge,5> edges{};int edgeCount=0;
        for(int i=0;i<n;++i){
            auto a=p[i],b=p[(i+1)%n];if(a.y>b.y)std::swap(a,b);
            if(b.y>a.y)edges[edgeCount++]={a,b,1.f/(b.y-a.y)};
        }
        ++out.stats.tests;
        for(int y=first;y<last;++y){
            if((y&63)==0&&req.serial->load(std::memory_order_relaxed)!=req.generation){out.cancelled=true;return out;}
            const float sy=y+.5f;std::array<Screen,5> hits{};int k=0;
            for(int i=0;i<edgeCount;++i){
                const auto& e=edges[i];
                if(sy>=e.a.y&&sy<e.b.y)hits[k++]=mix(e.a,e.b,reference?(sy-e.a.y)/(e.b.y-e.a.y):(sy-e.a.y)*e.inv);
            }
            if(k<2)continue;
            auto l=hits[0],r=hits[0];for(int i=1;i<k;++i){if(hits[i].x<l.x)l=hits[i];if(hits[i].x>r.x)r=hits[i];}
            if(r.x<=l.x||r.x<=0||l.x>=w)continue;
            const int x0=int(std::ceil(std::clamp(l.x-.5f,0.f,float(w)))),x1=int(std::ceil(std::clamp(r.x-.5f,0.f,float(w))));
            if(x0>=x1)continue;
            ++spans;
            const float inv=1.f/(r.x-l.x),dq=(r.q-l.q)*inv,du=(r.u-l.u)*inv,dv=(r.v-l.v)*inv;
            const size_t row=size_t(y)*w;
            for(int x=x0;x<x1;){
                const int block=std::min(8,x1-x);const float offset=x+.5f-l.x;
                float q=l.q+offset*dq;const float uq=l.u+offset*du,vq=l.v+offset*dv;
                const float endq=q+float(block-1)*dq;
                if(q<=0||endq<=0||!std::isfinite(q)||!std::isfinite(endq)){x+=block;continue;}
                if(!reference&&block==1&&q<=depth[row+x]){
                    ++coveredBlocks;++x;continue;
                }
                if(!reference&&block>1){
                    // Reject fully occluded blocks before perspective correction.
                    float testQ=q;bool visible=false;
                    for(int j=0;j<block;++j,testQ+=dq)
                        if(testQ>depth[row+x+j]){visible=true;break;}
                    if(!visible){++coveredBlocks;x+=block;continue;}
                }
                const float iq=1.f/q;
                float u=reference?uq/q:uq*iq,v=reference?vq/q:vq*iq;
                const float ie=block>1?1.f/endq:0.f;
                const float step=block>1?1.f/float(block-1):0.f;
                const float us=block>1?(reference?((uq+(block-1)*du)/endq-u)/(block-1):((uq+(block-1)*du)*ie-u)*step):0.f;
                const float vs=block>1?(reference?((vq+(block-1)*dv)/endq-v)/(block-1):((vq+(block-1)*dv)*ie-v)*step):0.f;
                if(!std::isfinite(u)||!std::isfinite(v)||!std::isfinite(us)||!std::isfinite(vs)){x+=block;continue;}
                auto tu=bits::fixed(double(u)*side),tv=bits::fixed(double(v)*side);
                const auto tsu=bits::fixed(double(us)*side),tsv=bits::fixed(double(vs)*side);
                for(int j=0;j<block;++j,++x,q+=dq,tu+=tsu,tv+=tsv){
                    const size_t at=row+x;
                    if(q>depth[at]){
                        if(card){
                            const unsigned cx=(tu>>16)&(side-1u),cy=(tv>>16)&(side-1u);
                            if(!texels[(cy<<shift)|cx])continue;
                        }
                        depth[at]=q;
                        out.pixels[at]=texels?bits::sample(texels,side,shift,tu,tv,seed,masks):0xff888888u;
                        ++out.stats.texels;
                    }
                }
            }
        }
    }
    }
    out.stats.ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    const auto ms=[](auto a,auto b){return std::chrono::duration<double,std::milli>(b-a).count();};
    out.milliseconds=out.stats.ms;out.ok=true;
    out.renderer=QStringLiteral("1985 Render 008 | clear %1 tex %2 conv %3 cull %4 draw %5 ms | faces %6/%7 quads %8/%9 cards %10 bake %11 ms tiny %12")
        .arg(ms(start,clearEnd),0,'f',1).arg(ms(clearEnd,textureEnd),0,'f',1)
        .arg(ms(sceneStart,sceneEnd),0,'f',1).arg(ms(sceneEnd,cullEnd),0,'f',1)
        .arg(std::max(0.0,out.stats.ms-ms(start,cullEnd)-bakeMs),0,'f',1)
        .arg(qulonglong(candidates)).arg(qulonglong(scene.obj.size()))
        .arg(qulonglong(quadDraws)).arg(qulonglong(prepared?prepared->quads:0))
        .arg(qulonglong(cardDraws)).arg(bakeMs,0,'f',1).arg(qulonglong(emptyGroups));
    return out;
}
}
