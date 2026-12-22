#include "m3d_lt25_upload_memo.h"
#include <cassert>
#include <iostream>
#include <random>
#include <stdexcept>
struct Payload {std::uint32_t words[3872]{};};
int main(){
    using m3d::lt25::UploadMemo;
    UploadMemo<Payload> memo;Payload p{},resident{};int r=1,c=2,other=3;
    unsigned writes=0;bool fail=false,throws=false;
    auto write=[&](const Payload& v){++writes;if(throws)throw std::runtime_error("write");if(fail)return false;resident=v;return true;};
    auto send=[&](bool enabled=true,const void* res=nullptr,const void* ctx=nullptr){return memo.submit(p,res?res:&r,ctx?ctx:&c,enabled,write);};
    assert(send());assert(send());assert(writes==1);
    p.words[3871]=17;assert(send());assert(writes==2);
    assert(send(true,&other));assert(writes==3);assert(send(true,&other,&other));assert(writes==4);
    assert(send(false));assert(send());assert(writes==6);
    memo.invalidate();fail=true;assert(!send());fail=false;assert(send());assert(writes==8);
    ++p.words[0];throws=true;try{send();assert(false);}catch(const std::runtime_error&){}throws=false;assert(send());assert(writes==10);
    memo.invalidate();memo.beginFrame();std::mt19937 rng(173);unsigned expected=0;
    for(int i=0;i<20000;++i){bool change=i==0||rng()%4==0;if(change){++p.words[rng()%3872];++expected;}assert(send());assert(std::memcmp(&p,&resident,sizeof(p))==0);}
    auto s=memo.counts();assert(s.uploads==expected&&s.skips==20000-expected&&s.bytesSkipped==s.skips*sizeof(Payload));
    std::cout<<"PASS 20000 payloads, uploads="<<s.uploads<<" skips="<<s.skips<<" bytes_skipped="<<s.bytesSkipped<<'\n';
}
