#pragma once
// NRU014: one canonical surface atlas per family, direct chart addressing.
// No screen-space view cache, triangles, DX/Vulkan or temporal prediction.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>
namespace nru014 {
constexpr double pi=3.14159265358979323846,eps=1.e-9;
struct V {
    double x=0,y=0,z=0;
    V operator+(V a)const{return {x+a.x,y+a.y,z+a.z};}
    V operator-(V a)const{return {x-a.x,y-a.y,z-a.z};}
    V operator*(double s)const{return {x*s,y*s,z*s};}
    double operator[](int i)const{return i==0?x:i==1?y:z;}
};
inline double dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline V cross(V a,V b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline V unit(V a){return a*(1/std::sqrt(dot(a,a)));}
struct Mat {std::array<V,3> c;
    V mul(V v)const{return c[0]*v.x+c[1]*v.y+c[2]*v.z;}
    V transpose(V v)const{return {dot(c[0],v),dot(c[1],v),dot(c[2],v)};}
};
inline Mat rotation(double yaw,double pitch,double roll){
    const double a=std::cos(yaw),b=std::sin(yaw),c=std::cos(pitch),d=std::sin(pitch),e=std::cos(roll),f=std::sin(roll);
    return Mat{{V{a*e+b*d*f,c*f,-b*e+a*d*f},V{-a*f+b*d*e,c*e,b*f+a*d*e},V{b*c,-d,a*c}}};
}
enum class Shape:uint32_t {Box=0,Sphere=1,Cylinder=2};
inline int charts(Shape s){return s==Shape::Box?6:s==Shape::Cylinder?3:1;}
struct RGB {double r=0,g=0,b=0;RGB operator*(double s)const{return {r*s,g*s,b*s};} RGB operator+(RGB q)const{return {r+q.r,g+q.g,b+q.b};}};
inline uint32_t pack(RGB c){auto v=[](double x){return uint32_t(std::lround(std::clamp(x,0.,1.)*255));};return v(c.r)<<16|v(c.g)<<8|v(c.b);}
inline RGB unpack(uint32_t c){return {double((c>>16)&255)/255.,double((c>>8)&255)/255.,double(c&255)/255.};}
inline bool periodic(Shape s,int chart){return s!=Shape::Box&&chart==0;}
// Synthetic teacher: continuous object-local surface signal; independent of camera.
// Real WARP material acquisition is deliberately not claimed by this prototype.
inline RGB teacher(Shape s,int style,int chart,double u,double v){
    double p=std::sin(2*pi*(4*u+v))*std::cos(2*pi*3*v);
    double q=std::cos(2*pi*(2*u-2*v+chart*.13));
    double t=.65+.20*p+.12*q;
    RGB base=style%3==0?RGB{.72,.59,.43}:style%3==1?RGB{.30,.64,.76}:RGB{.78,.44,.28};
    if(s==Shape::Sphere) t=.63+.19*std::cos(2*pi*u)*std::sin(pi*v)+.14*std::cos(4*pi*v);
    return base*t+RGB{.05,.05,.05};
}
struct Atlas{
    Shape shape;int style,size;std::vector<uint32_t> texels;
    Atlas(Shape s,int st,int n,bool bake=true):shape(s),style(st),size(n){
        if(n<2||n>1024)throw std::runtime_error("invalid atlas size");
        texels.resize(size_t(charts(s))*n*n);
        if(bake)for(int c=0;c<charts(s);++c)for(int y=0;y<n;++y)for(int x=0;x<n;++x)
            texels[(size_t(c)*n+y)*n+x]=pack(teacher(s,st,c,(x+.5)/n,(y+.5)/n));
    }
    RGB sample(int c,double u,double v)const{
        auto wrap=[&](int i){return periodic(shape,c)?(i%size+size)%size:std::clamp(i,0,size-1);};
        double x=u*size-.5,y=std::clamp(v,0.,1.)*size-.5;
        int ix=int(std::floor(x)),iy=int(std::floor(y));double fx=x-ix,fy=y-iy;
        auto at=[&](int a,int b){return unpack(texels[(size_t(c)*size+std::clamp(b,0,size-1))*size+wrap(a)]);};
        return (at(ix,iy)*(1-fx)+at(ix+1,iy)*fx)*(1-fy)+(at(ix,iy+1)*(1-fx)+at(ix+1,iy+1)*fx)*fy;
    }
};
struct Obj{
    unsigned family;V center,scale;Mat rotation;
    double radius(Shape s)const{
        if(s==Shape::Sphere)return std::max({scale.x,scale.y,scale.z});
        if(s==Shape::Cylinder)return std::hypot(std::max(scale.x,scale.z),scale.y);
        return std::sqrt(dot(scale,scale));
    }
    V local(V a)const{auto p=rotation.transpose(a);return {p.x/scale.x,p.y/scale.y,p.z/scale.z};}
    V normal(V a)const{return unit(rotation.mul({a.x/scale.x,a.y/scale.y,a.z/scale.z}));}
};
struct Hit{double t=std::numeric_limits<double>::infinity();V p,n;int chart=-1;double u=0,v=0;};
inline void boxAddress(Hit& h){
    int a=h.chart/2;
    h.u=.5+.5*(a==0?h.p.z:h.p.x);h.v=.5+.5*(a==1?h.p.z:h.p.y);
}
inline bool boxHit(V o,V d,Hit& h,bool reference){
    // Reference checks all six planes independently; fast path intersects slabs.
    if(reference){
        for(int a=0;a<3;++a)for(int sign=-1;sign<=1;sign+=2){
            if(std::abs(d[a])<eps)continue;
            double t=(sign-o[a])/d[a];V p=o+d*t;
            if(t<=eps||t>=h.t)continue;
            if(std::abs(p[(a+1)%3])>1+eps||std::abs(p[(a+2)%3])>1+eps)continue;
            h.t=t;h.p=p;h.chart=2*a+(sign>0);h.n={a==0?double(sign):0,a==1?double(sign):0,a==2?double(sign):0};
        }
    }else{
        double lo=-std::numeric_limits<double>::infinity(),hi=std::numeric_limits<double>::infinity();
        int nearFace=-1,farFace=-1;
        for(int a=0;a<3;++a){
            if(std::abs(d[a])<eps){if(std::abs(o[a])>1)return false;continue;}
            double t0=(-1-o[a])/d[a],t1=(1-o[a])/d[a];int f0=2*a,f1=2*a+1;
            if(t0>t1){std::swap(t0,t1);std::swap(f0,f1);}
            if(t0>lo){lo=t0;nearFace=f0;}if(t1<hi){hi=t1;farFace=f1;}
            if(lo>hi)return false;
        }
        h.t=lo>eps?lo:hi;h.chart=lo>eps?nearFace:farFace;
        if(h.t<=eps||h.chart<0||!std::isfinite(h.t))return false;
        h.p=o+d*h.t;int a=h.chart/2;double s=h.chart%2?1:-1;
        h.n={a==0?s:0,a==1?s:0,a==2?s:0};
    }
    if(h.chart<0)return false;
    boxAddress(h);return true;
}
inline std::array<double,2> roots(double a,double b,double c){
    // Equation a*t*t+2*b*t+c=0. Stable near/far roots.
    double inf=std::numeric_limits<double>::infinity(),disc=b*b-a*c;
    if(a<=eps||disc<0)return {inf,inf};
    double q=-b-std::copysign(std::sqrt(disc),b);
    double x=q/a,y=std::abs(q)>eps?c/q:-b/a;
    return {std::min(x,y),std::max(x,y)};
}
inline double angle(V p){double u=std::atan2(p.z,p.x)/(2*pi)+.5;return u-std::floor(u);}
inline bool hit(Shape s,V o,V d,Hit& h,bool reference=false){
    h={};
    if(s==Shape::Box)return boxHit(o,d,h,reference);
    if(s==Shape::Sphere){
        for(double t:roots(dot(d,d),dot(o,d),dot(o,o)-1))if(t>eps&&t<h.t){h.t=t;h.p=o+d*t;h.n=unit(h.p);h.chart=0;}
        if(h.chart<0)return false;
        h.u=angle(h.p);h.v=std::acos(std::clamp(h.n.y,-1.,1.))/pi;return true;
    }
    for(double t:roots(d.x*d.x+d.z*d.z,o.x*d.x+o.z*d.z,o.x*o.x+o.z*o.z-1)){
        if(!std::isfinite(t)||t<=eps||t>=h.t)continue;
        V p=o+d*t;if(std::abs(p.y)>1+eps)continue;
        h.t=t;h.p=p;h.n=unit({p.x,0,p.z});h.chart=0;h.u=angle(p);h.v=.5+.5*p.y;
    }
    if(std::abs(d.y)>eps)for(int sign=-1;sign<=1;sign+=2){
        double t=(sign-o.y)/d.y;if(t<=eps||t>=h.t)continue;
        V p=o+d*t;if(p.x*p.x+p.z*p.z>1+eps)continue;
        h.t=t;h.p=p;h.n={0,double(sign),0};h.chart=sign>0?1:2;h.u=.5+.5*p.x;h.v=.5+.5*p.z;
    }return h.chart>=0;
}
struct Camera {
    V eye,f,r,u;int w,h;double tangent;
    Camera(V e,V target,int width,int height,double fov=55):eye(e),f(unit(target-e)),r(unit(cross(f,{0,1,0}))),u(cross(r,f)),w(width),h(height),tangent(std::tan(fov*pi/360.)){}
    V ray(int x,int y)const{return f+r*((2*(x+.5)/w-1)*tangent*w/h)+u*((1-2*(y+.5)/h)*tangent);}
};
struct Rect{int x0,y0,x1,y1;};
inline Rect bounds(const Camera& c,const Obj& o,Shape s){
    V p=o.center-c.eye;double x=dot(p,c.r),y=dot(p,c.u),z=dot(p,c.f),r=o.radius(s);
    if(z+r<=eps)return {0,0,0,0};
    if(z-r<=eps)return {0,0,c.w,c.h};
    double lx=1e30,hx=-1e30,ly=1e30,hy=-1e30;
    for(int a:{-1,1})for(int b:{-1,1}){
        double zz=z+b*r;
        double sx=(.5+(x+a*r)/zz/(2*c.tangent*c.w/c.h))*c.w;
        double sy=(.5-(y+a*r)/zz/(2*c.tangent))*c.h;
        lx=std::min(lx,sx);hx=std::max(hx,sx);ly=std::min(ly,sy);hy=std::max(hy,sy);
    }
    auto lo=[](double v,int n){return int(std::floor(std::clamp(v-1.,0.,double(n))));};
    auto hi=[](double v,int n){return int(std::ceil(std::clamp(v+1.,0.,double(n))));};
    return {lo(lx,c.w),lo(ly,c.h),hi(hx,c.w),hi(hy,c.h)};
}
struct Frame{
    std::vector<uint32_t> rgb,owner;std::vector<double> depth;
    uint64_t tests=0,hits=0,samples=0,binRefs=0;
};
inline Frame render(const Camera& c,const std::vector<Atlas>& atlases,const std::vector<Obj>& objects,bool brute=false,bool original=false){
    constexpr int tile=16;
    int nx=(c.w+tile-1)/tile,ny=(c.h+tile-1)/tile;
    std::vector<std::vector<unsigned>> bins(size_t(nx)*ny);
    std::vector<Rect> rectangles;std::vector<V> origins;rectangles.reserve(objects.size());origins.reserve(objects.size());
    Frame f;size_t n=size_t(c.w)*c.h;f.rgb.assign(n,0x263346);f.owner.assign(n,UINT32_MAX);f.depth.assign(n,std::numeric_limits<double>::infinity());
    for(unsigned i=0;i<objects.size();++i){
        const auto& o=objects[i];origins.push_back(o.local(c.eye-o.center));
        auto b=brute?Rect{0,0,c.w,c.h}:bounds(c,o,atlases.at(o.family).shape);rectangles.push_back(b);
        if(b.x0>=b.x1||b.y0>=b.y1)continue;
        for(int y=b.y0/tile;y<=(b.y1-1)/tile;++y)for(int x=b.x0/tile;x<=(b.x1-1)/tile;++x){bins[size_t(y)*nx+x].push_back(i);++f.binRefs;}
    }
    V light=unit({-.4,.9,.3});
    for(int y=0;y<c.h;++y)for(int x=0;x<c.w;++x){
        size_t k=size_t(y)*c.w+x;V ray=c.ray(x,y);Hit closest;
        for(unsigned i:bins[size_t(y/tile)*nx+x/tile]){
            auto b=rectangles[i];if(x<b.x0||x>=b.x1||y<b.y0||y>=b.y1)continue;
            ++f.tests;const auto& o=objects[i];Hit h;
            if(!hit(atlases[o.family].shape,origins[i],o.local(ray),h,brute))continue;
            ++f.hits;
            if(h.t<closest.t-1.e-8){closest=h;f.owner[k]=i;}
        }
        if(f.owner[k]!=UINT32_MAX){
            auto& o=objects[f.owner[k]];auto& a=atlases[o.family];f.depth[k]=closest.t;
            RGB color=original?teacher(a.shape,a.style,closest.chart,closest.u,closest.v):a.sample(closest.chart,closest.u,closest.v);
            f.rgb[k]=pack(color*(.30+.70*std::max(0.,dot(o.normal(closest.n),light))));++f.samples;
        }
    }return f;
}
}
