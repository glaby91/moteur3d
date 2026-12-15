// Receiver-only experiment. Input from ze2_scene.py, no source shading.
#include "../escargot/ze2_visibility.h"
#include "../escargot/atlas010.h"
#include <array>
#include <string>
#include <iostream>
#include <numeric>
#include <stdexcept>
using namespace m3d::escargot;
using V=ze2::Point;
using Tri=std::array<V,3>;
V read(){V p{};if(!(std::cin>>p.x>>p.y>>p.z))throw std::runtime_error("input");return p;}
V sub(V a,V b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
double dot(V a,V b){return a.x*b.x+a.y*b.y+a.z*b.z;}
V unit(V a){double d=std::sqrt(dot(a,a));return {a.x/d,a.y/d,a.z/d};}
struct Rect{int x,y,w,h;double area()const{return double(w)*h;}};
struct Run{
    int cap;
    double bonus;
    std::vector<bool> prior;
    uint64_t covered=0,changes=0,slots=0,visible=0;
};
int main(int argc,char** argv){
    const bool stability=argc==2&&std::string(argv[1])=="--stability";
    const bool tight=argc==2;
    int n=0;std::cin>>n;if(n!=620)return 1;
    std::vector<std::vector<Tri>> panels(n);
    for(auto& panel:panels){
        int count=0;std::cin>>count;if(count<1||count>2)return 2;
        while(count--)panel.push_back({read(),read(),read()});
    }
    std::cout<<"route,cap,bonus,coverage,changes_per_frame,mean_slots\n";
    for(int route=0;route<4;++route){
        V pos=read(),target=read();double fov=0;std::cin>>fov;
        // Identical lateral paths at one and four times the horizontal distance.
        if(stability){pos={32.356,1.855,41.826};target={44,4.9555,26};fov=61;}
        const double pi=std::acos(-1.),tanHalf=std::tan(fov*pi/360);
        int w=route<2?1920:1366,h=route<2?1080:768;
        std::vector<Run> runs;
        if(stability){
            for(double bonus:{1.35,1.6,2.,2.5})runs.push_back({64,bonus,std::vector<bool>(n)});
        }else for(int cap:{24,48,64,96})for(double bonus:{0.,1.,1.15,1.35,1.75})
            runs.push_back({cap,bonus,std::vector<bool>(n)});
        for(int frame=0;frame<256;++frame){
            double a=2*pi*(frame+.27*route)/256;
            if(stability)a=route%2?.003*std::sin(frame*.18):.24*std::sin(frame*.024);
            V d=sub(pos,target),off{d.x*std::cos(a)+d.z*std::sin(a),d.y,d.z*std::cos(a)-d.x*std::sin(a)};
            if(stability&&route>=2){off.x*=4;off.z*=4;}
            V eye=!stability&&route%2?pos:V{target.x+off.x,target.y+off.y,target.z+off.z};
            V f=unit(sub({},off)),r=unit({f.z,0,-f.x}),u={-f.y*r.z,f.z*r.x-f.x*r.z,f.y*r.x};
            auto camera=[&](V p){p=sub(p,eye);return V{dot(p,r)/tanHalf,dot(p,u)*w/(h*tanHalf),dot(p,f)};};
            ze2::Visibility coarse(160,90),mid(stability?480:1,stability?270:1),fine(640,360);
            std::vector<Rect> bounds(n);
            std::vector<int> ids;
            for(int i=0;i<n;++i){
                V lo{1e6,1e6,1e6},hi{-1e6,-1e6,-1e6};
                for(auto tri:panels[i]){
                    for(auto& p:tri){
                        lo={std::min(lo.x,p.x),std::min(lo.y,p.y),std::min(lo.z,p.z)};
                        hi={std::max(hi.x,p.x),std::max(hi.y,p.y),std::max(hi.z,p.z)};
                        p=camera(p);
                    }
                    if(stability)mid.add(i,tri[0],tri[1],tri[2]);
                    coarse.add(i,tri[0],tri[1],tri[2]);fine.add(i,tri[0],tri[1],tri[2]);
                }
                int l=w,t=h,b=0,right=0;
                auto include=[&](V p){
                    if(p.z<.079999) return;
                    double x=std::clamp((.5+.5*p.x/p.z)*w,0.,double(w)),y=std::clamp((.5-.5*p.y/p.z)*h,0.,double(h));
                    l=std::min(l,int(x));right=std::max(right,int(std::ceil(x)));
                    t=std::min(t,int(y));b=std::max(b,int(std::ceil(y)));
                };
                bool exact=tight;
                for(auto tri:panels[i])for(V vertex:tri)if(camera(vertex).z<.08)exact=false;
                if(exact){
                    for(auto tri:panels[i])for(V vertex:tri)include(camera(vertex));
                }else{
                    V corners[8];
                    for(int k=0;k<8;++k){
                        corners[k]=camera({k&1?lo.x:hi.x,k&2?lo.y:hi.y,k&4?lo.z:hi.z});
                        include(corners[k]);
                    }
                    for(int k=0;k<8;++k)for(int bit:{1,2,4})if(!(k&bit)){
                        V a=corners[k],b=corners[k|bit];
                        if((a.z>=.08)!=(b.z>=.08)){
                            double t=(.08-a.z)/(b.z-a.z);
                            include({a.x+t*(b.x-a.x),a.y+t*(b.y-a.y),.08});
                        }
                    }
                }
                if(right>l&&b>t&&(right-l)*(b-t)>=(stability?4:16)){bounds[i]={l,t,right-l,b-t};ids.push_back(i);}
            }
            auto samples=coarse.counts(n),better=mid.counts(n),truth=fine.counts(n);
            const auto total=std::accumulate(truth.begin(),truth.end(),0u);
            if(!total)return 3;
            for(auto& run:runs){
                auto order=ids;
                std::vector<double> scores(n);
                const bool spiral=stability&&run.bonus!=1.35;
                if(stability&&!spiral)order.erase(std::remove_if(order.begin(),order.end(),[&](int i){
                    return bounds[i].area()<16;
                }),order.end());
                for(int i:order)scores[i]=run.bonus?ze2::priority(bounds[i].area(),
                    spiral?better[i]:samples[i],double(w*h)/(spiral?129600:14400),
                    run.prior[i],run.bonus):bounds[i].area();
                std::stable_sort(order.begin(),order.end(),[&](int i,int j){
                    if(!run.bonus&&run.prior[i]!=run.prior[j])return bool(run.prior[i]);
                    return scores[i]>scores[j];
                });
                atlas010::Packer pack(w*3/4,h*3/4);
                std::vector<bool> chosen(n);
                int count=0;
                for(int i:order){
                    Rect q=bounds[i];atlas010::Tile tile;
                    int x=std::max(0,q.x-1),y=std::max(0,q.y-1);
                    if(count>=4&&!pack.add(x,y,std::min(w,q.x+q.w+1)-x,std::min(h,q.y+q.h+1)-y,w,h,50,tile))continue;
                    chosen[i]=true;run.covered+=truth[i];
                    if(++count==run.cap)break;
                }
                if(frame)for(int i=0;i<n;++i)run.changes+=chosen[i]!=run.prior[i];
                run.prior.swap(chosen);run.visible+=total;run.slots+=count;
            }
        }
        for(const auto& run:runs)
            std::cout<<route<<','<<run.cap<<','<<run.bonus<<','<<double(run.covered)/run.visible<<','<<run.changes/255.<<','<<run.slots/256.<<'\n';
    }
}
