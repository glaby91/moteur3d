#include "m3d_lt25_upload_memo.h"
#include <array>
#include <cstdint>
#include <iostream>

int main() {
    using Payload=std::array<std::uint32_t,4>;
    m3d::lt25::UploadMemo<Payload> first,second;
    int resources[2]{},context=0,writes=0;
    Payload data{{1,2,3,4}};
    auto write=[&](const Payload&){++writes;return true;};
    auto check=[&](bool ok,const char* message){
        if(!ok)std::cerr<<message<<'\n';
        return ok;
    };
    bool ok=true;
    ok&=check(first.submit(data,&resources[0],&context,true,write)&&writes==1,"first upload");
    ok&=check(first.submit(data,&resources[0],&context,true,write)&&writes==1,"same bytes");
    ok&=check(second.submit(data,&resources[1],&context,true,write)&&writes==2,"separate slot");
    ++data[3];
    ok&=check(first.submit(data,&resources[0],&context,true,write)&&writes==3,"changed bytes");
    first.invalidate();
    ok&=check(first.submit(data,&resources[0],&context,true,write)&&writes==4,"recreated buffer");
    ok&=check(first.submit(data,&resources[1],&context,true,write)&&writes==5,"changed resource");
    ok&=check(first.submit(data,&resources[1],&context,false,write)&&writes==6,"disabled memo");
    ok&=check(!first.submit(data,&resources[1],&context,true,[](const Payload&){return false;}),"failed upload");
    ok&=check(first.submit(data,&resources[1],&context,true,write)&&writes==7,"retry after failure");
    return ok?0:1;
}
