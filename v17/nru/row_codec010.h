#pragma once
// NRU010 lossless row vocabulary: zero runs, repeated pixels, delta-coded literal depths.
// The original 3-byte interleaved record is always available as a fallback.
#include <cstdint>
#include <vector>
#include <array>
#include <stdexcept>
#include <algorithm>
namespace nru10row {
constexpr size_t Pixels=64,Bytes=Pixels*3;
using Raw=std::array<uint8_t,Bytes>;
inline void check(bool b,const char* s){if(!b)throw std::runtime_error(s);}
inline bool zero(const Raw& a,size_t i){return !(a[3*i]|a[3*i+1]|a[3*i+2]);}
inline bool same(const Raw& a,size_t i,size_t j){
    return a[3*i]==a[3*j]&&a[3*i+1]==a[3*j+1]&&a[3*i+2]==a[3*j+2];
}
inline void var(std::vector<uint8_t>& out,uint32_t v){
    while(v>=128){out.push_back(uint8_t((v&127)|128));v>>=7;}out.push_back(uint8_t(v));
}
inline void value(std::vector<uint8_t>& out,const Raw& a,size_t i,int& previous){
    out.push_back(a[3*i]);
    int d=int(a[3*i+1])|(int(a[3*i+2])<<8),delta=d-previous;
    var(out,uint32_t(delta>=0?2*delta:-2*delta-1));previous=d;
}
inline std::vector<uint8_t> encode(const Raw& a){
    std::vector<uint8_t> out;out.reserve(Bytes+1);out.push_back(1);
    size_t i=0;int prev=0;
    while(i<Pixels){
        if(zero(a,i)){
            size_t n=1;while(n<128&&i+n<Pixels&&zero(a,i+n))++n;
            out.push_back(uint8_t(n-1));i+=n;prev=0;continue;
        }
        size_t n=1;while(n<64&&i+n<Pixels&&same(a,i,i+n))++n;
        if(n>=2){out.push_back(uint8_t(192+n-1));value(out,a,i,prev);i+=n;continue;}
        n=1;
        while(n<64&&i+n<Pixels&&!zero(a,i+n)){
            if(i+n+1<Pixels&&same(a,i+n,i+n+1))break;
            ++n;
        }
        out.push_back(uint8_t(128+n-1));
        for(size_t j=0;j<n;++j)value(out,a,i+j,prev);
        i+=n;
    }
    if(out.size()>=Bytes+1){out.clear();out.push_back(0);out.insert(out.end(),a.begin(),a.end());}
    return out;
}
inline Raw decode(const std::vector<uint8_t>& in){
    check(!in.empty()&&in.size()<=Bytes+1,"invalid tile length");Raw out{};
    if(in[0]==0){check(in.size()==Bytes+1,"invalid raw tile");std::copy(in.begin()+1,in.end(),out.begin());return out;}
    check(in[0]==1,"invalid codec");size_t p=1,i=0;int prev=0;
    auto get=[&](){check(p<in.size(),"truncated tile");return unsigned(in[p++]);};
    auto pixel=[&](){
        unsigned a=get(),v=0;bool end=false;
        for(unsigned shift=0;shift<=14;shift+=7){unsigned b=get();v|=(b&127)<<shift;if(!(b&128)){end=true;break;}}
        check(end&&v<=131070,"invalid depth delta");
        int d=prev+((v&1)?-int((v+1)/2):int(v/2));
        check(d>=0&&d<=65535,"depth outside uint16");prev=d;
        return std::array<uint8_t,3>{uint8_t(a),uint8_t(d),uint8_t(d>>8)};
    };
    while(i<Pixels){
        unsigned cmd=get(),n=cmd<128?cmd+1:(cmd&63)+1;check(n<=Pixels-i,"tile run overflow");
        if(cmd<128){i+=n;prev=0;continue;}
        if(cmd>=192){
            auto a=pixel();for(unsigned j=0;j<n;++j,++i)std::copy(a.begin(),a.end(),out.begin()+3*i);
        }else for(unsigned j=0;j<n;++j,++i){auto a=pixel();std::copy(a.begin(),a.end(),out.begin()+3*i);}
    }
    check(p==in.size(),"trailing tile data");return out;
}
inline void selftest(){
    Raw a{};
    check(decode(encode(a))==a,"empty tile");
    for(size_t i=0;i<Pixels;++i){a[3*i]=255;a[3*i+1]=uint8_t(i);a[3*i+2]=uint8_t(i>>8);}
    check(decode(encode(a))==a,"depth ramp");
    a.fill(255);check(decode(encode(a))==a,"repeat");
    uint32_t state=42;
    for(unsigned trial=0;trial<64;++trial){
        for(auto& x:a){state=state*1664525u+1013904223u;x=uint8_t(state>>24);}
        if(trial&1)for(size_t i=0;i<Pixels;i+=3)a[3*i]=a[3*i+1]=a[3*i+2]=0;
        check(decode(encode(a))==a,"random tile");
    }
    bool rejected=false;try{decode({1,255});}catch(const std::runtime_error&){rejected=true;}
    check(rejected,"truncation not rejected");
}
}
