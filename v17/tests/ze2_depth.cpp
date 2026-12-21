// Independent ray/triangle oracle for the receiver visibility buffer.
#include "../escargot/ze2_visibility.h"
#include <array>
#include <iostream>
#include <random>
using namespace m3d::escargot::ze2;
using Tri=std::array<Point,3>;
Point sub(Point a,Point b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
Point cross(Point a,Point b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
double dot(Point a,Point b){return a.x*b.x+a.y*b.y+a.z*b.z;}
double hit(const Tri& t,Point ray){
    auto u=sub(t[1],t[0]),v=sub(t[2],t[0]),p=cross(ray,v),origin=sub({},t[0]);
    double det=dot(p,u);
    if(std::abs(det)<1e-14)return 0;
    double a=dot(origin,p)/det;
    auto q=cross(origin,u);
    double b=dot(ray,q)/det;
    return a>=0&&b>=0&&a+b<=1?dot(v,q)/det:0;
}
int main(){
    std::mt19937 rng(170650);
    std::uniform_real_distribution<double> xy(-5,5),z(.081,12);
    constexpr int w=32,h=18;
    for(int k=0;k<2048;++k){
        // Keep the original 1024 all-in-front trials. Exercise both sides
        // of the near plane with the same independent ray oracle.
        if(k==1024)z=std::uniform_real_distribution<double>(-2.,3.);

        Visibility mask(w,h);
        std::array<Tri,8> scene;
        for(size_t i=0;i<scene.size();++i){
            auto& t=scene[i];
            for(auto& p:t)p={xy(rng),xy(rng),z(rng)};
            mask.add(i,t[0],t[1],t[2]);
        }
        std::vector<unsigned> expected(scene.size());
        for(int y=0;y<h;++y)for(int x=0;x<w;++x){
            Point ray{(2.*x+1)/w-1,1-(2.*y+1)/h,1};
            double depth=1e9;
            size_t owner=scene.size();
            for(size_t i=0;i<scene.size();++i){
                double d=hit(scene[i],ray);
                if(d>=.08&&d<depth){owner=i;depth=d;}
            }
            if(owner<scene.size())++expected[owner];
        }
        if(mask.counts(scene.size())!=expected)return 1;
    }
    Visibility edge(1,1);
    // Clipped area survives, but its projection misses the centre pixel.
    if(!edge.add(0,{0,0,.07},{1,0,1},{0,1,1})||edge.counts(1)[0])return 2;
    if(edge.add(0,{},{},{})||edge.add(0,{-1,-1,.01},{1,-1,.04},{0,1,.07}))return 3;
    if(!edge.add(0,{0,1,.07},{-1,-1,1},{1,-1,1})||edge.counts(1)[0]!=1)return 4;
    std::cout<<"2048 depth histograms agree with independent ray tests\n";
}
