// ZE2 optical proxy experiment. Actual triangle rasterization into a finite mirror.
// Standalone synthetic surfaces, no NRU or WARP runtime dependency.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
namespace zeproxy {
constexpr double pi=3.14159265358979323846;
struct V{double x=0,y=0,z=0;V operator+(V b)const{return{x+b.x,y+b.y,z+b.z};}V operator-(V b)const{return{x-b.x,y-b.y,z-b.z};}V operator*(double s)const{return{x*s,y*s,z*s};}};
double dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
double len(V a){return std::sqrt(dot(a,a));}
V unit(V a){return a*(1/std::max(1e-12,len(a)));}
V reflect(V p,V o,V n){return p-n*(2*dot(p-o,n));}
void check(bool b,const char* why){if(!b)throw std::runtime_error(why);}
std::vector<std::array<int,2>> spiral(int n){
    std::vector<std::array<int,2>> out;int x=(n-1)/2,y=x;
    auto add=[&](){if(x>=0&&x<n&&y>=0&&y<n)out.push_back({x,y});};add();
    const int dx[]={1,0,-1,0},dy[]={0,1,0,-1};
    for(int l=1,d=0;out.size()<size_t(n*n);++l)for(int t=0;t<2;++t,++d)for(int j=0;j<l;++j){x+=dx[d%4];y+=dy[d%4];add();}
    return out;
}
constexpr int high=32;
struct Vertex {V p,local;};
struct Tri {uint32_t a,b,c;};
struct Mesh {std::vector<Vertex> vertices;std::vector<Tri> triangles;};
struct Bank {
    int shape;
    std::array<std::vector<V>,6> faces;
    explicit Bank(int s):shape(s){
        // Sample each complete canonical surface once, centre-out. All lower meshes reuse this data.
        auto order=spiral(high+1);
        for(int f=0;f<6;++f){faces[f].resize((high+1)*(high+1));
            for(auto xy:order){double u=2.*xy[0]/high-1,v=2.*xy[1]/high-1,sg=f%2?1.:-1.;
                V p=f/2==0?V{sg,u,v}:f/2==1?V{u,sg,v}:V{u,v,sg};
                if(shape==1)p=unit(p);
                if(shape==2){V q=unit(p);double d=1+.22*std::sin(5*q.x)*std::cos(5*q.y)*std::sin(5*q.z);p=q*d;}
                faces[f][size_t(xy[1])*(high+1)+xy[0]]=p;
            }
        }
    }
    Mesh mesh(int n)const{
        check(n>0&&high%n==0,"LOD grid divisor");Mesh m;
        for(int f=0;f<6;++f){
            unsigned base=unsigned(m.vertices.size());
            for(int y=0;y<=n;++y)for(int x=0;x<=n;++x){
                V p=faces[f][size_t(y*(high/n))*(high+1)+x*(high/n)];
                m.vertices.push_back({p,p});
            }
            for(int y=0;y<n;++y)for(int x=0;x<n;++x){
                unsigned a=base+unsigned(y*(n+1)+x),b=a+1,c=a+unsigned(n+1),d=c+1;
                m.triangles.push_back({a,b,d});m.triangles.push_back({a,d,c});
            }
        }
        check(m.triangles.size()==size_t(12*n*n),"actual triangle count");
        return m;
    }
};
struct Obj {unsigned family;V center,scale;double yaw;};
V world(V p,const Obj& o){
    p={p.x*o.scale.x,p.y*o.scale.y,p.z*o.scale.z};double a=std::cos(o.yaw),b=std::sin(o.yaw);
    return o.center+V{a*p.x+b*p.z,p.y,-b*p.x+a*p.z};
}
struct Mirror{V origin,right,up,normal;double extent;};
struct Pixel{uint32_t rgb=0x203040;unsigned owner=0;double depth=std::numeric_limits<double>::infinity();};
struct P{double x,y,q;V local;};
double edge(P a,P b,double x,double y){return (b.x-a.x)*(y-a.y)-(b.y-a.y)*(x-a.x);}
uint32_t texture(V p,unsigned id){
    // Separate continuous object-local colour; same shader for high and low LOD.
    double t=.65+.22*std::sin(7*p.x+3*p.y)*std::cos(6*p.z-2*p.y);
    std::array<V,3> c{{{.82,.52,.24},{.28,.68,.85},{.7,.76,.39}}};V v=c[id%3]*t;
    auto cv=[](double x){return unsigned(std::lround(255*std::clamp(x,0.,1.)));};
    return (cv(v.x)<<16)|(cv(v.y)<<8)|cv(v.z);
}
std::vector<Pixel> render(int w,const Mirror& mirror,V eye,const std::vector<Obj>& objects,const std::array<Mesh,3>& meshes){
    std::vector<Pixel> out(size_t(w)*w);
    double e=dot(eye-mirror.origin,mirror.normal);check(e>1e-6,"camera mirror side");
    for(unsigned id=0;id<objects.size();++id){auto& o=objects[id];auto& m=meshes[o.family];std::vector<P> proj;proj.reserve(m.vertices.size());
        for(auto v:m.vertices){
            V p=world(v.p,o);check(dot(p-mirror.origin,mirror.normal)>1e-6,"test object crosses mirror");
            V virtualP=reflect(p,mirror.origin,mirror.normal);double d=dot(eye-virtualP,mirror.normal);check(d>e,"virtual depth");
            V hit=eye+(virtualP-eye)*(e/d)-mirror.origin;
            proj.push_back({(.5+.5*dot(hit,mirror.right)/mirror.extent)*w,(.5-.5*dot(hit,mirror.up)/mirror.extent)*w,1/d,v.local});
        }
        for(auto t:m.triangles){
            P a=proj[t.a],b=proj[t.b],c=proj[t.c];double ar=edge(a,b,c.x,c.y);if(std::abs(ar)<1e-10)continue;
            // Only test pixel centres in the original box. Keep a margin for
            // the -1e-9 barycentric tolerance and clamp before conversion.
            auto bounds=[w](double u,double v,double z){
                double lo=std::min({u,v,z}),hi=std::max({u,v,z});
                double pad=4e-9*(1+hi-lo);
                int first=int(std::clamp(std::ceil(lo-.5-pad),0.,double(w)));
                int end=int(std::clamp(std::floor(hi-.5+pad)+1,0.,double(w)));
                return std::pair<int,int>{first,end};
            };
            auto [x0,x1]=bounds(a.x,b.x,c.x);
            if(x0>=x1)continue;
            auto [y0,y1]=bounds(a.y,b.y,c.y);
            if(y0>=y1)continue;
            for(int y=y0;y<y1;++y)for(int x=x0;x<x1;++x){
                double aa=edge(b,c,x+.5,y+.5)/ar,bb=edge(c,a,x+.5,y+.5)/ar,cc=1-aa-bb;
                if(std::min({aa,bb,cc})<-1e-9)continue;
                double q=aa*a.q+bb*b.q+cc*c.q;if(q<=0)continue;double d=1/q;
                auto& pix=out[size_t(y)*w+x];if(d>=pix.depth-1e-9)continue;
                V local=(a.local*(aa*a.q)+b.local*(bb*b.q)+c.local*(cc*c.q))*(1/q);
                pix={texture(local,o.family),id+1,d};
            }
        }
    }
    return out;
}
struct Metric{uint64_t inter=0,uni=0,owner=0,foreground=0,n=0;double err=0,depth=0;};
void compare(Metric& m,const std::vector<Pixel>& a,const std::vector<Pixel>& b){
    check(a.size()==b.size(),"frame size");
    for(size_t i=0;i<a.size();++i){auto x=a[i],y=b[i];++m.n;
        if(x.owner||y.owner){++m.uni;if(x.owner&&y.owner)++m.inter;}
        if(y.owner){++m.foreground;if(x.owner==y.owner){++m.owner;m.depth+=std::abs(x.depth-y.depth);}}
        for(unsigned shift:{0u,8u,16u})m.err+=std::abs(int((x.rgb>>shift)&255)-int((y.rgb>>shift)&255));
    }
}
void ppm(const std::filesystem::path& path,int w,const std::vector<Pixel>& a){
    std::ofstream f(path,std::ios::binary);f<<"P6\n"<<w<<' '<<w<<"\n255\n";
    for(auto p:a)for(int shift:{16,8,0})f.put(char((p.rgb>>shift)&255));
    check(bool(f),"capture write");
}
}
int main(int argc,char** argv){
    using namespace zeproxy;using Clock=std::chrono::steady_clock;
    try{
        std::filesystem::path out=argc>1?argv[1]:"ze2-proxy";std::filesystem::create_directories(out);
        auto start=Clock::now();std::array<Bank,3> banks{{Bank(0),Bank(1),Bank(2)}};
        auto acquisition=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        std::array<std::array<Mesh,3>,6> lods;std::array<int,6> ns{{1,2,4,8,16,32}};
        size_t bankBytes=0,meshBytes=0;
        for(auto& b:banks)for(auto& f:b.faces)bankBytes+=f.capacity()*sizeof(V);
        for(size_t i=0;i<ns.size();++i)for(int f=0;f<3;++f){lods[i][f]=banks[f].mesh(ns[i]);meshBytes+=lods[i][f].vertices.capacity()*sizeof(Vertex)+lods[i][f].triangles.capacity()*sizeof(Tri);}
        check(bankBytes+meshBytes<=32u*1024u*1024u,"proxy memory envelope");
        std::cout<<"acquisition_ms,"<<acquisition<<"\nbank_bytes,"<<bankBytes<<"\nall_lod_mesh_bytes,"<<meshBytes<<"\n";
        // Separate three shapes and a composite with occlusion between objects.
        std::vector<Obj> objs{{0,{-1.15,-.15,4.2},{.8,.22,.85},.5},{1,{.65,.1,4.8},{.95,.95,.95},.0},{2,{-.15,.6,6.1},{.8,1.1,.8},.4}};
        std::ofstream csv(out/"proxy.csv");csv<<"mirror_px,scene,triangles_per_object,mean_ms,silhouette_iou,owner_recall,mae_rgb,mean_depth_error\n";
        for(int w:{32,64,128})for(int scene=0;scene<4;++scene){
            std::vector<Obj> instances=scene==3?objs:std::vector<Obj>{objs[size_t(scene)]};
            std::vector<std::pair<Mirror,V>> cameras;std::vector<std::vector<Pixel>> reference;
            // Tilt the mirror independently at each camera, not just reuse a single reflected image.
            for(int k=0;k<12;++k){double a=(k+.5)*2*pi/12,b=.22*std::sin(a);
                Mirror m{{0,0,0},{std::cos(b),0,-std::sin(b)},{0,1,0},{std::sin(b),0,std::cos(b)},1.35};
                V eye{1.8*std::cos(a),.7*std::sin(a),3.7+.3*std::cos(2*a)};cameras.push_back({m,eye});
                reference.push_back(render(w,m,eye,instances,lods.back()));
            }
            for(size_t l=0;l<lods.size();++l){
                Metric metric;double elapsed=0;
                for(size_t k=0;k<cameras.size();++k){auto& cam=cameras[k];start=Clock::now();
                    auto image=render(w,cam.first,cam.second,instances,lods[l]);elapsed+=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
                    compare(metric,image,reference[k]);
                    if(w==128&&scene==3&&k==0&&(l==0||l==2||l==3||l==5))ppm(out/("composite-"+std::to_string(ns[l])+".ppm"),w,image);
                }
                check(metric.uni>0&&metric.foreground>0,"empty test scene");
                double iou=double(metric.inter)/metric.uni,recall=double(metric.owner)/metric.foreground,mae=metric.err/(3*metric.n),dep=metric.depth/std::max<uint64_t>(1,metric.owner);
                if(l==lods.size()-1)check(iou==1&&recall==1&&mae==0&&dep==0,"reference parity");
                auto row=[&](std::ostream& f){f<<std::fixed<<std::setprecision(6)<<w<<','<<scene<<','<<12*ns[l]*ns[l]<<','<<elapsed/cameras.size()<<','<<iou<<','<<recall<<','<<mae<<','<<dep<<'\n';};row(csv);row(std::cout);
            }
        }
        // Per-family calibrated geometry budgets; use a different camera trajectory for evaluation.
        // Train separately at each mirror resolution, not on the final composite.
        std::ofstream adaptive(out/"adaptive.csv");adaptive<<"mirror_px,box_triangles,sphere_triangles,irregular_triangles,total_triangles,reference_triangles,mean_ms,reference_ms,silhouette_iou,owner_recall,mae_rgb,mean_depth_error\n";
        for(int w:{32,64,128}){
            std::array<size_t,3> levels{};
            for(unsigned f=0;f<3;++f){
                std::vector<Obj> single{objs[f]};
                // Reference depends on family, resolution and pose only.
                std::array<std::vector<Pixel>,12> reference;
                for(size_t l=0;l<lods.size();++l){
                    Metric metric;
                    for(int k=0;k<12;++k){double a=(k+.5)*2*pi/12,b=.22*std::sin(a);
                        Mirror m{{0,0,0},{std::cos(b),0,-std::sin(b)},{0,1,0},{std::sin(b),0,std::cos(b)},1.35};
                        V eye{1.8*std::cos(a),.7*std::sin(a),3.7+.3*std::cos(2*a)};
                        if(l==0)reference[k]=render(w,m,eye,single,lods.back());
                        compare(metric,render(w,m,eye,single,lods[l]),reference[k]);
                    }
                    double iou=double(metric.inter)/metric.uni,recall=double(metric.owner)/metric.foreground,mae=metric.err/(3*metric.n);
                    if(iou>=.97&&recall>=.97&&mae<=.20){levels[f]=l;break;}
                    check(l+1<lods.size(),"calibration must accept reference");
                }
            }
            std::array<Mesh,3> selected{{lods[levels[0]][0],lods[levels[1]][1],lods[levels[2]][2]}};
            Metric metric;double elapsed=0,refMs=0;
            for(int k=0;k<24;++k){
                double a=(k+.173)*2*pi/24,b=.27*std::cos(a+.13);
                Mirror m{{.12*std::sin(a),.08*std::cos(a),0},{std::cos(b),0,-std::sin(b)},{0,1,0},{std::sin(b),0,std::cos(b)},1.35};
                V eye{2.1*std::cos(a),.85*std::sin(a),4.0+.45*std::cos(2*a+.2)};
                start=Clock::now();auto im=render(w,m,eye,objs,selected);elapsed+=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
                start=Clock::now();auto ref=render(w,m,eye,objs,lods.back());refMs+=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
                compare(metric,im,ref);
                if(k==0&&w==128){ppm(out/"adaptive-holdout.ppm",w,im);ppm(out/"reference-holdout.ppm",w,ref);}
            }
            size_t total=0;for(auto& mesh:selected)total+=mesh.triangles.size();
            double iou=double(metric.inter)/metric.uni,recall=double(metric.owner)/metric.foreground,mae=metric.err/(3*metric.n),dep=metric.depth/std::max<uint64_t>(1,metric.owner);
            auto row=[&](std::ostream& f){f<<std::fixed<<std::setprecision(6)<<w<<','<<selected[0].triangles.size()<<','<<selected[1].triangles.size()<<','<<selected[2].triangles.size()<<','<<total<<','<<3*12*high*high<<','<<elapsed/24<<','<<refMs/24<<','<<iou<<','<<recall<<','<<mae<<','<<dep<<'\n';};
            row(adaptive);std::cout<<"ADAPTIVE,";row(std::cout);
            // Report the held-out quality gate; do not silently approve failures.
            std::cout<<"HOLDOUT,"<<w<<','<<(iou>=.97&&recall>=.97&&mae<=.25?"PASS":"REJECT")<<'\n';
        }
        check(bool(adaptive),"adaptive csv write");
        check(bool(csv),"csv write");return 0;
    }catch(const std::exception& e){std::cerr<<"ZE2 proxy FAIL: "<<e.what()<<'\n';return 1;}
}
