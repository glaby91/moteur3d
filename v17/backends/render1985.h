#pragma once
// 1985 Render: portable software scanline backend for actual WARP geometry.
// DDA prototype is unsuitable for arbitrary overlapping floors/ceilings.
// Perspective-correct UV in blocks; no rays, shadow construction or PBR.
#include "../moteur3d_v17_render.h"
#include "retro1985_bits.h"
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
    const std::size_t budget=qEnvironmentVariableIntValue("M3D_1985_32K")==1?32768u:2097152u;
    if(bank.same(req,root,budget))return bank;
    bank=TextureBank{};
    bank.owner=req.scene;bank.revision=scene.gpuCacheRevision;bank.root=root;bank.budget=budget;
    const unsigned side=bits::sideFor(scene.mat.size(),budget-sizeof(bits::Masks),sizeof(Tile));
    if(!side)return bank;
    const std::size_t area=std::size_t(side)*side;
    bank.tiles.resize(scene.mat.size());bank.pixels.resize(area*scene.mat.size());
    for(std::size_t m=0;m<scene.mat.size();++m){
        const auto& mat=scene.mat[m];auto& tile=bank.tiles[m];
        tile={m*area,side,bits::shiftFor(side)};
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
    const auto& bank=prepareTextures(req);
    const int strength=std::clamp(qEnvironmentVariableIsSet("M3D_1985_XOR_BITS")?
        qEnvironmentVariableIntValue("M3D_1985_XOR_BITS"):2,0,4);
    const bits::Masks masks{unsigned(strength)};
    const unsigned phase=qEnvironmentVariableIntValue("M3D_1985_XOR_ANIMATE")==1?
        unsigned(req.generation):0u;
    constexpr float nearZ=.05f;
    size_t index=0;
    for(const auto& o:scene.obj){
        if((index++&1023u)==0&&req.serial->load(std::memory_order_relaxed)!=req.generation){out.cancelled=true;return out;}
        if(o.kind!=m3d::Kind::Triangle)continue;
        // Transparent surfaces are omitted in this initial opaque backend.
        const Tile* tile=nullptr;
        if(size_t(o.mat)<scene.mat.size()){
            if(scene.mat[o.mat].transmissionPercent>=50)continue;
            if(size_t(o.mat)<bank.tiles.size())tile=&bank.tiles[o.mat];
        }
        const unsigned side=tile?tile->side:1u,shift=tile?tile->shift:0u;
        const auto* texels=tile?bank.pixels.data()+tile->offset:nullptr;
        const unsigned seed=unsigned(o.mat)^phase;
        const std::array<Vertex,3> src{{vertex(o.a,o.uv0),vertex(o.b,o.uv1),vertex(o.c,o.uv2)}};
        bool valid=true;for(const auto& a:src)valid=valid&&std::isfinite(a.x)&&std::isfinite(a.y)&&std::isfinite(a.z)&&std::isfinite(a.u)&&std::isfinite(a.v);
        if(!valid)continue;
        std::array<Vertex,4> clipped{};int n=0;
        for(int i=0;i<3;++i){const auto a=src[i],b=src[(i+1)%3];const bool ai=a.z>=nearZ,bi=b.z>=nearZ;
            if(ai)clipped[n++]=a;
            if(ai!=bi){auto p=mix(a,b,(nearZ-a.z)/(b.z-a.z));p.z=nearZ;clipped[n++]=p;}
        }
        if(n<3)continue;
        std::array<Screen,4> p{};for(int i=0;i<n;++i)p[i]=project(clipped[i]);
        float ymin=p[0].y,ymax=p[0].y;valid=true;
        for(int i=0;i<n;++i){valid=valid&&std::isfinite(p[i].x)&&std::isfinite(p[i].y);ymin=std::min(ymin,p[i].y);ymax=std::max(ymax,p[i].y);}
        if(!valid||ymax<=0||ymin>=h)continue;
        const int first=int(std::ceil(std::clamp(ymin-.5f,0.f,float(h)))),last=int(std::ceil(std::clamp(ymax-.5f,0.f,float(h))));
        ++out.stats.tests;
        for(int y=first;y<last;++y){
            if((y&63)==0&&req.serial->load(std::memory_order_relaxed)!=req.generation){out.cancelled=true;return out;}
            const float sy=y+.5f;std::array<Screen,4> hits{};int k=0;
            for(int i=0;i<n;++i){auto a=p[i],b=p[(i+1)%n];if(a.y>b.y)std::swap(a,b);if(sy>=a.y&&sy<b.y)hits[k++]=mix(a,b,(sy-a.y)/(b.y-a.y));}
            if(k<2)continue;
            auto l=hits[0],r=hits[0];for(int i=1;i<k;++i){if(hits[i].x<l.x)l=hits[i];if(hits[i].x>r.x)r=hits[i];}
            if(r.x<=l.x||r.x<=0||l.x>=w)continue;
            const int x0=int(std::ceil(std::clamp(l.x-.5f,0.f,float(w)))),x1=int(std::ceil(std::clamp(r.x-.5f,0.f,float(w))));
            const float inv=1.f/(r.x-l.x),dq=(r.q-l.q)*inv,du=(r.u-l.u)*inv,dv=(r.v-l.v)*inv;
            const size_t row=size_t(y)*w;
            for(int x=x0;x<x1;){
                const int block=std::min(8,x1-x);const float offset=x+.5f-l.x;
                float q=l.q+offset*dq;const float uq=l.u+offset*du,vq=l.v+offset*dv;
                const float endq=q+float(block-1)*dq;
                if(q<=0||endq<=0||!std::isfinite(q)||!std::isfinite(endq)){x+=block;continue;}
                float u=uq/q,v=vq/q;
                const float us=block>1?((uq+(block-1)*du)/endq-u)/(block-1):0.f;
                const float vs=block>1?((vq+(block-1)*dv)/endq-v)/(block-1):0.f;
                if(!std::isfinite(u)||!std::isfinite(v)||!std::isfinite(us)||!std::isfinite(vs)){x+=block;continue;}
                auto tu=bits::fixed(double(u)*side),tv=bits::fixed(double(v)*side);
                const auto tsu=bits::fixed(double(us)*side),tsv=bits::fixed(double(vs)*side);
                for(int j=0;j<block;++j,++x,q+=dq,tu+=tsu,tv+=tsv){
                    const size_t at=row+x;
                    if(q>depth[at]){
                        depth[at]=q;
                        out.pixels[at]=texels?bits::sample(texels,side,shift,tu,tv,seed,masks):0xff888888u;
                        ++out.stats.texels;
                    }
                }
            }
        }
    }
    out.stats.ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    out.milliseconds=out.stats.ms;out.ok=true;out.renderer=QStringLiteral("1985 Render 004 — XOR | %1 bytes | RGB %2 / LIGHT %3 / erreurs %4").arg(qulonglong(bank.pixels.size()*sizeof(uint32_t)+bank.tiles.size()*sizeof(Tile)+sizeof(masks))).arg(bank.colorFiles).arg(bank.lightFiles).arg(bank.badFiles);return out;
}
}
