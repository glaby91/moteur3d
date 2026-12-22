#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
namespace m3d::zmemory {
constexpr uint32_t side=16, cells=side*side*side, header=6, payload=header+cells+1;
constexpr float worldLimit=1.e6f;
inline uint32_t bits(float f){uint32_t u;std::memcpy(&u,&f,4);return u;}
inline float real(uint32_t u){float f;std::memcpy(&f,&u,4);return f;}
inline int32_t signedBits(uint32_t u){int32_t s;std::memcpy(&s,&u,4);return s;}
inline bool buildLightGrid(const float (&lights)[256][4],uint32_t count,std::vector<uint32_t>& out){
    out.clear();if(count<8||count>256)return false;
    double low[3]={1.e30,1.e30,1.e30},high[3]={-1.e30,-1.e30,-1.e30};
    double radius[256]{};bool any=false;
    for(uint32_t i=0;i<count;++i){
        for(unsigned a=0;a<4;++a)if(!std::isfinite(lights[i][a])||std::abs(lights[i][a])>worldLimit)return false;
        if(lights[i][3]<=0.f)continue;
        double scale=1.;for(unsigned a=0;a<3;++a)scale=std::max(scale,std::abs(double(lights[i][a])));
        radius[i]=double(lights[i][3])+1.e-5*(scale+double(lights[i][3]))+1.e-5;
        for(unsigned a=0;a<3;++a){low[a]=std::min(low[a],double(lights[i][a])-radius[i]);high[a]=std::max(high[a],double(lights[i][a])+radius[i]);}any=true;
    }
    if(!any)return false;
    double step[3];int32_t origin[3];out.assign(payload,0u);
    for(unsigned a=0;a<3;++a){
        step[a]=.25;while(step[a]*14.<high[a]-low[a])step[a]*=2.;
        const double o=std::floor(low[a]/step[a])-1.;
        if(std::abs(o)>8000000.){out.clear();return false;}
        origin[a]=int32_t(o);out[a]=uint32_t(origin[a]);out[3+a]=bits(float(1./step[a]));
    }
    uint32_t total=0;
    for(uint32_t z=0;z<side;++z)for(uint32_t y=0;y<side;++y)for(uint32_t x=0;x<side;++x){
        const uint32_t cell=x+side*(y+side*z);out[header+cell]=total;
        const uint32_t xyz[3]={x,y,z};double mn[3],mx[3];
        for(unsigned a=0;a<3;++a){mn[a]=(double(origin[a])+xyz[a])*step[a];mx[a]=mn[a]+step[a];}
        for(uint32_t i=0;i<count;++i){
            if(radius[i]<=0.)continue;
            double d2=0.;for(unsigned a=0;a<3;++a){const double d=std::max({0.,mn[a]-double(lights[i][a]),double(lights[i][a])-mx[a]});d2+=d*d;}
            if(d2>radius[i]*radius[i])continue;
            if((total&3u)==0u)out.push_back(0u);
            out[payload+(total>>2u)]|=i<<((total&3u)*8u);++total;
        }
    }
    out[header+cells]=total;
    if(uint64_t(total)*4u>=uint64_t(cells)*count*3u){out.clear();return false;}
    return true;
}
inline std::vector<uint32_t> lightCandidates(const std::vector<uint32_t>& data,const float (&p)[3],uint32_t count,bool emptyOutside=false){
    auto all=[&](){std::vector<uint32_t> v(count);for(uint32_t i=0;i<count;++i)v[i]=i;return v;};
    if(data.size()<payload)return all();
    int32_t c[3];for(unsigned a=0;a<3;++a){if(!std::isfinite(p[a])||std::abs(p[a])>worldLimit)return all();
        const float q=std::floor(p[a]*real(data[3+a]));if(std::abs(q)>8000016.f)return all();
        c[a]=int32_t(q)-signedBits(data[a]);}
    for(unsigned a=0;a<3;++a)if(c[a]<0||c[a]>=int32_t(side))return emptyOutside?std::vector<uint32_t>{}:all();
    const uint32_t cell=uint32_t(c[0]+16*(c[1]+16*c[2]));uint32_t first=data[header+cell],end=data[header+cell+1];
    if(end<first||end-first>=count*3u/4u||end>data[header+cells]||uint64_t(payload)+((uint64_t(end)+3u)>>2u)>data.size())return all();
    std::vector<uint32_t> ids;ids.reserve(end-first);for(uint32_t j=first;j<end;++j)ids.push_back((data[payload+(j>>2u)]>>((j&3u)*8u))&255u);return ids;
}
} // namespace m3d::zmemory
