#include "../backends/retro1985_bits.h"
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
using namespace cse::retro1985;
int main(){
    unsigned count=0;
    for(unsigned a=0;a<256;++a)for(unsigned b=0;b<256;++b){
        const unsigned expected=(a*b+127)/255;
        const unsigned rgb=a*0x010101u;
        if(lit(rgb,static_cast<std::uint8_t>(b))!=(0xff000000u|expected*0x010101u))return 1;
        ++count;
    }
    const std::uint32_t t[4]={0xff000000u,0xffbb8855u,0xff123456u,0xffabcdefu};
    const Masks off{0};
    for(int y=-128;y<128;++y)for(int x=-128;x<128;++x){
        const auto u=fixed(x+.25),v=fixed(y+.25);
        const auto ref=t[(unsigned(y)&1)*2+(unsigned(x)&1)];
        if(sample(t,2,1,u,v,0,off)!=ref)return 2;
        for(unsigned b=0;b<=4;++b){
            const Masks m{b};
            const auto val=sample(t,2,1,u,v,17,m);
            if((val^ref)&~mask(255,b))return 3;
            if(ref==0xff000000u&&val!=ref)return 4;
            if(sample(t,2,1,u,v,17,m)!=val)return 5;
            ++count;
        }
    }
    for(unsigned n=1;n<=256;++n){
        for(unsigned budget:{32768u,2097152u}){
            const unsigned side=sideFor(n,budget-sizeof(Masks),16);
            if(!side||(side&(side-1))||std::size_t(n)*(16+4*side*side)+sizeof(Masks)>budget)return 6;
            ++count;
        }
    }
    if(fixed(-.5)!=0xffff8000u||fixed(65536.5)!=32768u||fixed(-65536.5)!=0xffff8000u)return 7;
    std::printf("1985 Boolean kernel: %u checks PASS\n",count);
}
