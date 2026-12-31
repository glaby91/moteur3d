#include "../backends/planar_shadow_footprint.h"

#include <array>
#include <cstdio>
#include <random>

using namespace cse::warp::v18backends::planar_shadow;
#define CHECK(x) do { if(!(x)) { std::fprintf(stderr,"Failed at line %d: %s\n",__LINE__,#x); return 1; } } while(false)

struct Box {
    Vec3 center,half;
    double angle;
    Vec3 world(Vec3 p)const {
        const double c=std::cos(angle),s=std::sin(angle);
        return center+Vec3{c*p.x-s*p.z,p.y,s*p.x+c*p.z};
    }
    Vec3 localVector(Vec3 p)const {
        const double c=std::cos(angle),s=std::sin(angle);
        return {c*p.x+s*p.z,p.y,-s*p.x+c*p.z};
    }
    std::array<Vec3,8> vertices()const {
        std::array<Vec3,8> v{};
        for(unsigned i=0;i<8;++i)v[i]=world({i&1?half.x:-half.x,
            i&2?half.y:-half.y,i&4?half.z:-half.z});
        return v;
    }
    // Independent ray/box slab intersection in the box's local coordinates.
    bool hit(Vec3 origin,Vec3 direction,double maxDistance)const {
        const auto o=localVector(origin-center),d=localVector(direction);
        const double o3[]={o.x,o.y,o.z},d3[]={d.x,d.y,d.z},h[]={half.x,half.y,half.z};
        double near=0.,far=maxDistance;
        for(unsigned i=0;i<3;++i) {
            if(std::abs(d3[i])<1.e-12) {
                if(o3[i]<-h[i]||o3[i]>h[i])return false;
            } else {
                double a=(-h[i]-o3[i])/d3[i],b=(h[i]-o3[i])/d3[i];
                if(a>b)std::swap(a,b);
                near=std::max(near,a);far=std::min(far,b);
                if(near>far)return false;
            }
        }
        return far>0. && near<maxDistance;
    }
};
int main() {
    const Plane plane=Plane::make({0,0,0},{0,1,0});
    CHECK(plane.valid);
    CHECK(!Plane::make({0,0,0},{0,0,0}).valid);
    std::mt19937 rng(18072);
    std::uniform_real_distribution<double> pos(-15,15),height(2,7),size(.2,1.5),angle(-3,3);
    size_t tested=0;
    for(unsigned i=0;i<150;++i) {
        Box box{{pos(rng),height(rng),pos(rng)},{size(rng),size(rng),size(rng)},angle(rng)};
        const Vec3 sun{pos(rng),8.+size(rng),pos(rng)};
        const Vec3 light{pos(rng),15.,pos(rng)};
        auto directional=Footprint::directional(plane,box.vertices(),sun);
        auto point=Footprint::point(plane,box.vertices(),light);
        CHECK(directional.valid() && point.valid());
        const Vec3 delta{.2,-.05,-.3};
        CHECK(directional.translate(delta));
        box.center=box.center+delta;
        const auto rebuilt=Footprint::directional(plane,box.vertices(),sun);
        point=Footprint::point(plane,box.vertices(),light);
        for(unsigned j=0;j<800;++j) {
            const Vec3 p{pos(rng),0,pos(rng)};
            const auto a=directional.classify(p),b=rebuilt.classify(p),c=point.classify(p);
            if(a!=Coverage::Uncertain && b!=Coverage::Uncertain) {
                CHECK(a==b);
                CHECK((a==Coverage::Inside)==box.hit(p,sun,1.e6));
                ++tested;
            }
            if(c!=Coverage::Uncertain) {
                CHECK((c==Coverage::Inside)==box.hit(p,light-p,1.));
                ++tested;
            }
        }
    }
    Box box{{0,2,0},{1,1,1},0};
    CHECK(!Footprint::directional(plane,box.vertices(),{1,0,0}).valid());
    CHECK(!Footprint::point(plane,box.vertices(),{0,2,0}).valid());
    auto p=Footprint::point(plane,box.vertices(),{0,10,0});
    CHECK(!p.translate({1,0,0}));
    CHECK(p.classify({0,0,0})==Coverage::Uncertain);
    auto d=Footprint::directional(plane,box.vertices(),{0,1,0});
    CHECK(!d.translate({0,-2,0}));
    std::printf("Planar shadow footprints: %zu independent ray/box comparisons OK\n",tested);
    return 0;
}
