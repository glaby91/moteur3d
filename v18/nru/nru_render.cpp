#include "nru_render.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>

namespace cse::warp::nru {
namespace {
struct V { double x,y,z; };
V add(V a,V b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
V sub(V a,V b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
V mul(V a,double b){return {a.x*b,a.y*b,a.z*b};}
double dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
V cross(V a,V b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
V vec(const float* p){return {p[0],p[1],p[2]};}
V unit(V a){double d=std::sqrt(dot(a,a));return d>1e-12?mul(a,1/d):V{0,0,0};}
V transform(const std::array<float,16>& m,V p) {
    return {m[0]*p.x+m[4]*p.y+m[8]*p.z+m[12],
            m[1]*p.x+m[5]*p.y+m[9]*p.z+m[13],
            m[2]*p.x+m[6]*p.y+m[10]*p.z+m[14]};
}
V normal(const std::array<float,9>& m,V p) {
    return unit({m[0]*p.x+m[3]*p.y+m[6]*p.z,
                 m[1]*p.x+m[4]*p.y+m[7]*p.z,
                 m[2]*p.x+m[5]*p.y+m[8]*p.z});
}
double linear(double x){return x<=.04045?x/12.92:std::pow((x+.055)/1.055,2.4);}
uint8_t encoded(double x) {
    x=std::clamp(x,0.,1.);
    return uint8_t(std::lround(255*(x<=.0031308?12.92*x:1.055*std::pow(x,1/2.4)-.055)));
}
}
bool setTransform(Instance& i,const float* w) {
    if(!w) return false;
    for(int k=0;k<16;++k) if(!std::isfinite(w[k])) return false;
    if(std::abs(w[3])+std::abs(w[7])+std::abs(w[11])>1e-5 || std::abs(w[15]-1)>1e-5) return false;
    std::array<float,16> m{};
    for(int c=0;c<4;++c) for(int r=0;r<4;++r) {
        double v=0; for(int k=0;k<4;++k) v+=double(w[k*4+r])*i.meshFromMaster[c*4+k];
        if(!std::isfinite(v) || std::abs(v)>std::numeric_limits<float>::max()) return false;
        m[c*4+r]=float(v);
    }
    V a{m[0],m[1],m[2]},b{m[4],m[5],m[6]},c{m[8],m[9],m[10]};
    V x=cross(b,c),y=cross(c,a),z=cross(a,b);
    double d=dot(a,x); if(std::abs(d)<1e-12) return false;
    x=mul(x,1/d);y=mul(y,1/d);z=mul(z,1/d);
    // Columns of inverse transpose.
    std::array<float,9> n{float(x.x),float(x.y),float(x.z),float(y.x),float(y.y),float(y.z),float(z.x),float(z.y),float(z.z)};
    for(float f:n) if(!std::isfinite(f)) return false;
    // Upper bound on squared scale from the absolute row sums of A^T A.
    double scale=std::sqrt(std::max({dot(a,a)+std::abs(dot(a,b))+std::abs(dot(a,c)),
        dot(b,b)+std::abs(dot(b,a))+std::abs(dot(b,c)),dot(c,c)+std::abs(dot(c,a))+std::abs(dot(c,b))}));
    if(!std::isfinite(scale) || scale>std::numeric_limits<float>::max()) return false;
    std::copy(w,w+16,i.worldFromMesh.begin()); i.worldFromMaster=m; i.normalFromMaster=n;
    i.radiusScale=float(scale); return true;
}
CseWarpBackendStatus compose(const Bank& bank,const std::vector<Instance>& items,
    const CseWarpFrameV1& f,CseWarpOutputV1& o,CseWarpFrameResultV1& result) {
    using Clock=std::chrono::steady_clock; const auto start=Clock::now();
    if(!o.pixels || !o.width || !o.height || o.width>16384 || o.height>16384 ||
       (o.pixel_format!=CSE_WARP_PIXEL_RGBA8 && o.pixel_format!=CSE_WARP_PIXEL_BGRA8) ||
       o.row_stride_bytes<uint64_t(o.width)*4 || o.row_stride_bytes>SIZE_MAX/o.height ||
       (f.lighting.light_count && !f.lighting.lights)) return CSE_WARP_BACKEND_INVALID_ARGUMENT;
    auto finite3=[](const float* p){return std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]);};
    if(!finite3(f.camera.position) || !finite3(f.camera.target) || !finite3(f.camera.up) ||
       !finite3(f.lighting.ambient_color) || !std::isfinite(f.lighting.ambient_intensity))
        return CSE_WARP_BACKEND_INVALID_ARGUMENT;
    for(uint32_t k=0;k<f.lighting.light_count;++k) {
        const auto& l=f.lighting.lights[k];
        if(!finite3(l.position_or_direction) || !finite3(l.color) || !finite3(l.emission_direction) ||
           !std::isfinite(l.intensity) || !std::isfinite(l.radius) || !std::isfinite(l.cone_cos))
            return CSE_WARP_BACKEND_INVALID_ARGUMENT;
    }
    auto cancelled=[&](){return f.is_cancelled && f.is_cancelled(f.cancellation_user_data,f.generation);};
    if(cancelled()) return CSE_WARP_BACKEND_CANCELLED;
    V eye=vec(f.camera.position),forward=unit(sub(vec(f.camera.target),eye));
    V right=unit(cross(forward,vec(f.camera.up))),up=unit(cross(right,forward));
    double fov=f.camera.field_of_view_radians,near=f.camera.near_plane,far=f.camera.far_plane;
    if(dot(forward,forward)<.5 || dot(right,right)<.5 || !(fov>0 && fov<3.14159265) ||
       !(near>0 && far>near) || !std::isfinite(f.exposure)) return CSE_WARP_BACKEND_INVALID_ARGUMENT;
    double focal=(f.camera.field_of_view_axis==CSE_WARP_FOV_HORIZONTAL?o.width:o.height)*.5/std::tan(fov*.5);
    std::vector<float> depth(size_t(o.width)*o.height,std::numeric_limits<float>::infinity());
    for(uint32_t y=0;y<o.height;++y) {
        if(cancelled()) return CSE_WARP_BACKEND_CANCELLED;
        auto* row=o.pixels+size_t(y)*size_t(o.row_stride_bytes);
        for(uint32_t x=0;x<o.width;++x) {row[4*x]=0;row[4*x+1]=0;row[4*x+2]=0;row[4*x+3]=255;}
    }
    for(const auto& item:items) {
        if(cancelled()) return CSE_WARP_BACKEND_CANCELLED;
        const auto& master=bank.masters[item.master]; ++result.draw_calls;
        for(uint64_t j=0;j<master.count;++j) {
            if((j&4095)==0 && cancelled()) return CSE_WARP_BACKEND_CANCELLED;
            const auto& p=bank.points[size_t(master.first+j)];
            V world=transform(item.worldFromMaster,vec(p.position)),rel=sub(world,eye);
            double z=dot(rel,forward); if(z<near || z>far) continue;
            double sx=o.width*.5+focal*dot(rel,right)/z,sy=o.height*.5-focal*dot(rel,up)/z;
            double radius=std::clamp(focal*p.radius*item.radiusScale/z,.5,128.);
            if(!std::isfinite(sx) || !std::isfinite(sy) || !std::isfinite(radius) ||
               sx+radius<0 || sy+radius<0 || sx-radius>=o.width || sy-radius>=o.height) continue;
            int x0=int(std::max(0.,std::floor(sx-radius))),x1=int(std::min(double(o.width-1),std::ceil(sx+radius)));
            int y0=int(std::max(0.,std::floor(sy-radius))),y1=int(std::min(double(o.height-1),std::ceil(sy+radius)));
            V n=normal(item.normalFromMaster,vec(p.normal)),view=unit(sub(eye,world));
            double ambient[3];
            for(int k=0;k<3;++k) {
                double c=f.lighting.ambient_color[k];
                if(f.lighting.color_encoding==1) c=linear(std::max(0.,c));
                ambient[k]=std::max(0.,c*f.lighting.ambient_intensity);
            }
            double lit[3]{ambient[0],ambient[1],ambient[2]},spec[3]{};
            for(uint32_t l=0;l<f.lighting.light_count;++l) {
                const auto& light=f.lighting.lights[l]; if(!light.enabled) continue;
                V dir; double attenuation=1;
                if(light.kind==0) dir=unit(mul(vec(light.position_or_direction),-1));
                else {
                    V delta=sub(vec(light.position_or_direction),world); double dist=std::sqrt(dot(delta,delta));
                    if(light.radius<=0 || dist>=light.radius || dist<1e-9) continue;
                    dir=mul(delta,1/dist); double t=1-dist/light.radius; attenuation=t*t;
                    if(light.kind==2 && dot(mul(dir,-1),unit(vec(light.emission_direction)))<light.cone_cos) continue;
                }
                double nd=std::max(0.,dot(n,dir)),rough=std::clamp(double(p.roughness),.04,1.);
                double shine=nd>0?std::pow(std::max(0.,dot(n,unit(add(dir,view)))),std::min(512.,2/(rough*rough)-2)):0;
                for(int k=0;k<3;++k) {
                    double c=light.color[k];if(f.lighting.color_encoding==1)c=linear(std::max(0.,c));
                    c=std::max(0.,c*light.intensity*attenuation);
                    lit[k]+=c*nd;spec[k]+=c*shine;
                }
            }
            uint8_t rgb[3]; double metal=std::clamp(double(p.metallic),0.,1.);
            for(int k=0;k<3;++k) {
                double base=std::max(0.,double(p.base[k]));
                rgb[k]=encoded((base*lit[k]*(1-metal)+spec[k]*(.04*(1-metal)+base*metal))*std::max(0.,double(f.exposure)));
            }
            for(int y=y0;y<=y1;++y) for(int x=x0;x<=x1;++x) {
                double dx=x+.5-sx,dy=y+.5-sy;if(dx*dx+dy*dy>radius*radius) continue;
                size_t at=size_t(y)*o.width+size_t(x);if(z>=depth[at])continue;
                depth[at]=float(z);auto* dst=o.pixels+size_t(y)*size_t(o.row_stride_bytes)+size_t(x)*4;
                bool bgra=o.pixel_format==CSE_WARP_PIXEL_BGRA8;
                dst[0]=rgb[bgra?2:0];dst[1]=rgb[1];dst[2]=rgb[bgra?0:2];dst[3]=255;
            }
        }
    }
    result.cpu_milliseconds=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
    return CSE_WARP_BACKEND_OK;
}
}
