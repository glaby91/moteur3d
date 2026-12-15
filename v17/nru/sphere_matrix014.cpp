#include "sphere_matrix014.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
namespace fs=std::filesystem;
using namespace nru014;
using Clock=std::chrono::steady_clock;
void require(bool b,const char* why){if(!b)throw std::runtime_error(why);}
double ms(Clock::time_point t){return std::chrono::duration<double,std::milli>(Clock::now()-t).count();}
void put(std::ostream& f,uint32_t v,int n){for(int i=0;i<n;++i)f.put(char(v>>(8*i)));}
uint32_t get(std::istream& f,int n){uint32_t v=0;for(int i=0;i<n;++i){int b=f.get();if(b<0)throw std::runtime_error("truncated bank");v|=uint32_t(b)<<(8*i);}return v;}
void bmp(const fs::path& path,int w,int h,const std::vector<uint32_t>& p){
    std::ofstream f(path,std::ios::binary);int stride=(3*w+3)&~3;
    f.write("BM",2);put(f,54+stride*h,4);put(f,0,4);put(f,54,4);
    put(f,40,4);put(f,w,4);put(f,h,4);put(f,1,2);put(f,24,2);
    put(f,0,4);put(f,stride*h,4);for(int i=0;i<4;++i)put(f,0,4);
    for(int y=h-1;y>=0;--y){for(int x=0;x<w;++x)put(f,p[size_t(y)*w+x],3);for(int x=w*3;x<stride;++x)f.put(0);}
    require(bool(f),"BMP write");
}
void saveBank(const fs::path& path,const std::vector<Atlas>& a){
    std::ofstream f(path,std::ios::binary);f.write("NS14",4);put(f,1,4);put(f,uint32_t(a.size()),4);
    for(auto& q:a){put(f,uint32_t(q.shape),4);put(f,q.style,4);put(f,q.size,4);put(f,uint32_t(q.texels.size()),4);for(auto p:q.texels)put(f,p,3);}
    require(bool(f),"atlas write");
}
std::vector<Atlas> loadBank(const fs::path& path){
    std::ifstream f(path,std::ios::binary);char magic[4]{};f.read(magic,4);
    require(std::string(magic,4)=="NS14"&&get(f,4)==1,"bank format");
    uint32_t count=get(f,4);require(count>0&&count<=256,"bank family count");
    std::vector<Atlas> a;uint64_t total=0;
    for(uint32_t i=0;i<count;++i){
        uint32_t s=get(f,4),style=get(f,4),n=get(f,4),size=get(f,4);
        require(s<=2&&style<=100&&n>=2&&n<=1024,"bank metadata");
        auto sh=Shape(s);require(size==uint32_t(charts(sh))*n*n,"bank texel count");
        total+=size;require(total<=16*1024*1024,"bank memory limit");
        a.emplace_back(sh,int(style),int(n),false);for(auto& p:a.back().texels)p=get(f,3);
    }
    require(f.peek()==EOF,"trailing bank bytes");return a;
}
void selftest(){
    for(double a:{-.8,0.,.9})for(double b:{-.6,0.,.7})for(double c:{-.4,0.,.5}){
        auto r=rotation(a,b,c);V p{.3,-1.7,2.2};auto q=r.transpose(r.mul(p));
        require(dot(q-p,q-p)<1.e-24,"matrix inverse");
    }
    Hit h;require(hit(Shape::Box,{0,0,3},{0,0,-1},h)&&std::abs(h.t-2)<eps&&h.chart==5,"box front");
    require(hit(Shape::Box,{0,0,0},{1,0,0},h)&&std::abs(h.t-1)<eps&&h.chart==1,"box inside");
    require(hit(Shape::Sphere,{0,0,3},{0,0,-1},h)&&std::abs(h.t-2)<eps,"sphere front");
    require(hit(Shape::Cylinder,{0,3,0},{0,-1,0},h)&&std::abs(h.t-2)<eps&&h.chart==1,"cylinder cap");
    require(hit(Shape::Cylinder,{3,0,0},{-1,0,0},h)&&std::abs(h.t-2)<eps&&h.chart==0,"cylinder side");
    Atlas a(Shape::Cylinder,0,64);auto x=a.sample(0,0,.4),y=a.sample(0,1,.4);
    require(std::abs(x.r-y.r)+std::abs(x.g-y.g)+std::abs(x.b-y.b)<eps,"360 seam");
    require(!hit(Shape::Sphere,{0,0,3},{0,0,1},h),"behind camera");
}
std::vector<Obj> scene(){
    std::vector<Obj> o;
    auto add=[&](unsigned f,V p,V s,double y=0,double x=0,double z=0){o.push_back({f,p,s,rotation(y,x,z)});};
    add(0,{0,-.17,0},{7,.17,7});
    for(int z=-3;z<=3;++z)for(int x=-3;x<=3;++x){
        add(0,{x*1.72,.035,z*1.72},{.82,.035,.82});
        if((x+z)%3==0&&x*x+z*z>3)add(2,{x*1.72,.95,z*1.72},{.26,.9,.26},.2*x,.12*z,.05*x);
    }
    add(1,{0,1.35,0},{1.25,1.25,1.25},.6,.24,.1);
    add(0,{1.9,.45,0},{.9,.4,.7},.52,.17,.12);
    add(1,{-2,.72,-.8},{.65,.65,.65},.3,0,.5);
    add(2,{0,.65,2.2},{.65,.6,.65},.35,.3,.2);
    return o;
}
struct Error{uint64_t owners=0,depths=0,n=0;double sum=0;unsigned max=0;};
Error compare(const Frame& a,const Frame& b){
    Error e;e.n=a.rgb.size();
    for(size_t i=0;i<a.rgb.size();++i){
        if(a.owner[i]!=b.owner[i])++e.owners;
        if(std::isfinite(a.depth[i])!=std::isfinite(b.depth[i])||(std::isfinite(a.depth[i])&&std::abs(a.depth[i]-b.depth[i])>1.e-7))++e.depths;
        for(int shift:{0,8,16}){unsigned x=(a.rgb[i]>>shift)&255,y=(b.rgb[i]>>shift)&255,d=x>y?x-y:y-x;e.sum+=d;e.max=std::max(e.max,d);}
    }return e;
}
int main(int argc,char** argv){
    try{
        selftest();
        fs::path out=argc>1?argv[1]:"nru014-results";
        int w=argc>2?std::stoi(argv[2]):320,h=argc>3?std::stoi(argv[3]):180;
        require(w>=64&&w<=1920&&h>=64&&h<=1080,"resolution");
        fs::create_directories(out);
        auto start=Clock::now();
        std::vector<Atlas> atlas;atlas.emplace_back(Shape::Box,0,128);atlas.emplace_back(Shape::Sphere,1,128);atlas.emplace_back(Shape::Cylinder,2,128);
        saveBank(out/"objects.ns14",atlas);
        double bake=ms(start);auto learned=loadBank(out/"objects.ns14");
        for(size_t i=0;i<atlas.size();++i)require(atlas[i].texels==learned[i].texels,"bank roundtrip");
        auto objects=scene();
        for(size_t i=0;i<learned.size();++i){auto& a=learned[i];std::vector<uint32_t> p(size_t(a.size)*a.size*charts(a.shape));for(int c=0;c<charts(a.shape);++c)for(int y=0;y<a.size;++y)for(int x=0;x<a.size;++x)p[size_t(y)*a.size*charts(a.shape)+c*a.size+x]=a.texels[(size_t(c)*a.size+y)*a.size+x];bmp(out/("atlas-"+std::to_string(i)+".bmp"),a.size*charts(a.shape),a.size,p);}
        std::ofstream csv(out/"orbit.csv");csv<<"angle,render_ms,tests,visible_pixels,mae_rgb,max_rgb,owner_errors,depth_errors,brute_ms,brute_tests\n";
        double total=0,bruteMs=0,sum=0;unsigned maxError=0;uint64_t pixels=0,tests=0,bruteTests=0,matchingTests=0,owners=0,depths=0;
        for(int i=0;i<72;++i){
            // Deliberately offset the test angles; no camera pose is used in baking.
            double angleDeg=2.5+i*5.,a=angleDeg*pi/180.,r=10.+1.2*std::sin(a*3);
            Camera cam({r*std::cos(a),3.7+.9*std::sin(2*a),r*std::sin(a)},{0,.6,0},w,h);
            start=Clock::now();auto f=render(cam,learned,objects);double elapsed=ms(start);total+=elapsed;tests+=f.tests;
            bool independent=i%6==0;start=Clock::now();
            auto ref=render(cam,learned,objects,independent,true);double bm=independent?ms(start):0.;
            if(independent){bruteMs+=bm;bruteTests+=ref.tests;matchingTests+=f.tests;}
            auto e=compare(f,ref);sum+=e.sum;pixels+=e.n;owners+=e.owners;depths+=e.depths;maxError=std::max(maxError,e.max);
            csv<<angleDeg<<','<<elapsed<<','<<f.tests<<','<<f.samples<<','<<e.sum/(3*e.n)<<','<<e.max<<','<<e.owners<<','<<e.depths<<','<<bm<<','<<(independent?ref.tests:0)<<'\n';
            if(i%18==0){bmp(out/("orbit-"+std::to_string(i)+".bmp"),w,h,f.rgb);bmp(out/("reference-"+std::to_string(i)+".bmp"),w,h,ref.rgb);}
        }
        // Near/inside and nonuniform transformed object case: culling must stay conservative.
        Camera close({0,1.35,0},{1.9,.45,0},w,h);
        auto ca=render(close,learned,objects),cb=render(close,learned,objects,true,false);auto ce=compare(ca,cb);
        owners+=ce.owners;depths+=ce.depths;bmp(out/"inside.bmp",w,h,ca.rgb);
        double mae=sum/(3*pixels);
        std::ofstream json(out/"summary.json");
        json<<std::setprecision(10)<<"{\n"
          <<"  \"families\": "<<atlas.size()<<",\n  \"instances\": "<<objects.size()<<",\n"
          <<"  \"atlas_disk_bytes\": "<<fs::file_size(out/"objects.ns14")<<",\n"
          <<"  \"bake_ms\": "<<bake<<",\n  \"test_views\": 72,\n  \"brute_views\": 12,\n"
          <<"  \"width\": "<<w<<",\n  \"height\": "<<h<<",\n  \"mean_cpu_ms\": "<<total/72<<",\n"
          <<"  \"mean_brute_ms\": "<<bruteMs/12<<",\n  \"object_tests\": "<<tests<<",\n"
          <<"  \"brute_matched_tests\": "<<bruteTests<<",\n  \"accelerated_matched_tests\": "<<matchingTests<<",\n"
          <<"  \"mae_rgb_8bit\": "<<mae<<",\n  \"max_rgb_8bit\": "<<maxError<<",\n"
          <<"  \"owner_errors\": "<<owners<<",\n  \"depth_errors\": "<<depths<<",\n"
          <<"  \"triangle_submissions\": 0,\n  \"teacher\": \"synthetic canonical surface function\",\n"
          <<"  \"backend\": \"portable CPU analytic surface composer\"\n}\n";
        json.close();std::ifstream report(out/"summary.json");std::cout<<report.rdbuf();
        require(owners==0&&depths==0,"visibility or depth regression");
        require(mae<.6&&maxError<=6,"canonical atlas reconstruction tolerance");
        return 0;
    }catch(const std::exception& e){std::cerr<<"NRU014 FAIL: "<<e.what()<<'\n';return 1;}
}
