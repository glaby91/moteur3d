#include "m3d_zmemory006.h"
#include "coverage.h"
#include <random>
#include <iostream>
#include <vector>
#include <stdexcept>
using namespace warp::genesis009;
struct Level{unsigned size;std::vector<uint16_t> p;};
struct Material{std::vector<Level> m;};
void check(bool v){if(!v)throw std::runtime_error("parity");}
int main(){
    std::mt19937 r(9);uint64_t count=0;
    for(int pass=0;pass<500;++pass){
        std::vector<Material> m(24);
        for(unsigned i=0;i<m.size();++i){
            if(i%3==0&&i)m[i]=m[i-1];
            else m[i].m={{4,std::vector<uint16_t>(16,uint16_t(r()))},{2,std::vector<uint16_t>(4,uint16_t(r()))}};
        }
        auto rep=m3d::zm006::representatives(m,[](const auto& x)->const auto&{return x.m;});
        for(unsigned i=0;i<m.size();++i){check(rep[i]<=i&&m3d::zm006::equalChain(m[i].m,m[rep[i]].m));for(unsigned j=0;j<i;++j)if(m3d::zm006::equalChain(m[i].m,m[j].m))check(rep[i]==rep[j]);}
        for(int t=0;t<24;++t){
            std::array<Edge,3> e;
            int64_t x[3],y[3];for(int i=0;i<3;++i){x[i]=r()%(1920*256);y[i]=r()%(1080*256);}
            auto det=(x[1]-x[0])*(y[2]-y[0])-(y[1]-y[0])*(x[2]-x[0]);
            if(!det)continue;if(det<0){std::swap(x[1],x[2]);std::swap(y[1],y[2]);}
            for(int i=0;i<3;++i){int j=(i+1)%3;auto a=y[i]-y[j],b=x[j]-x[i];e[i]={a,b,-a*x[i]-b*y[i]-int64_t(r()%2)};}
            int ypix=r()%1080,lo=r()%1900,hi=lo+19,sx=r()%256,sy=r()%256;
            auto span=row(e,ypix,lo,hi,sx,sy);
            bool empty=true;
            for(int pix=lo;pix<=hi;++pix){
                bool expected=true;for(auto a:e)expected&=a.a*(int64_t(pix)*256+sx)+a.b*(int64_t(ypix)*256+sy)+a.c>=0;
                check(expected==(pix>=span.lo&&pix<=span.hi));empty&=!expected;++count;
            }
            if(reject(e,lo*256+sx,ypix*256+sy,hi*256+sx,ypix*256+sy))check(empty);
        }
    }
    std::cout<<"500 passes exact texture and coverage parity "<<count<<" samples\n";
}
