#include "nru_composer.h"
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <utility>

namespace cse::warp::nru {
namespace {
uint32_t u32(const uint8_t* p) {
    return uint32_t(p[0]) | uint32_t(p[1])<<8 | uint32_t(p[2])<<16 | uint32_t(p[3])<<24;
}
uint64_t u64(const uint8_t* p) { return uint64_t(u32(p)) | uint64_t(u32(p+4))<<32; }
float f32(const uint8_t* p) { auto n=u32(p); float f; std::memcpy(&f,&n,4); return f; }
bool finite(const float* p, size_t n) {
    for(size_t i=0;i<n;++i) if(!std::isfinite(p[i])) return false;
    return true;
}
bool affine(const std::array<float,16>& m) {
    if(!finite(m.data(),16) || std::abs(m[3])+std::abs(m[7])+std::abs(m[11])>1e-5f ||
       std::abs(m[15]-1)>1e-5f) return false;
    const double d=double(m[0])*(double(m[5])*m[10]-double(m[9])*m[6])
        -double(m[4])*(double(m[1])*m[10]-double(m[9])*m[2])
        +double(m[8])*(double(m[1])*m[6]-double(m[5])*m[2]);
    return std::abs(d)>1e-12;
}
}
bool loadBank(const std::string& path, Bank& bank, std::string& error) {
    auto fail=[&](const char* s){error=s; return false;};
    std::ifstream in(path,std::ios::binary|std::ios::ate);
    if(!in) return fail("NRU bank cannot be opened");
    const auto length=in.tellg();
    if(length<24 || length>std::streamoff(2ull*1024*1024*1024))
        return fail("NRU bank size outside reference backend limits");
    in.seekg(0);
    uint8_t header[24];
    if(!in.read(reinterpret_cast<char*>(header),24) || std::memcmp(header,"WNRU038",8))
        return fail("Invalid NRU bank signature");
    const uint32_t nm=u32(header+8), nb=u32(header+12);
    const uint64_t np=u64(header+16), size=uint64_t(length);
    if(!nm || !nb || !np || np>(size-24)/48 ||
       uint64_t(nm)>(size-24)/48 || uint64_t(nb)>(size-24)/80 ||
       24ull+48ull*nm+80ull*nb+48ull*np!=size)
        return fail("Invalid NRU bank counts");
    Bank next;
    try {
        next.masters.resize(nm); next.points.resize(size_t(np)); next.bindings.reserve(nb);
        uint8_t buf[80];
        for(auto& m:next.masters) {
            if(!in.read(reinterpret_cast<char*>(buf),48)) return fail("Truncated master table");
            std::memcpy(m.sha.data(),buf,32); m.first=u64(buf+32); m.count=u64(buf+40);
            if(!m.count || m.first>np || m.count>np-m.first) return fail("Invalid master span");
        }
        for(uint32_t i=0;i<nb;++i) {
            if(!in.read(reinterpret_cast<char*>(buf),80)) return fail("Truncated bindings");
            const uint64_t id=u64(buf); Binding b; b.master=u32(buf+8);
            for(size_t j=0;j<16;++j) b.meshFromMaster[j]=f32(buf+16+4*j);
            if(b.master>=nm || !affine(b.meshFromMaster) || !next.bindings.emplace(id,b).second)
                return fail("Invalid or duplicate binding");
        }
        for(auto& p:next.points) {
            if(!in.read(reinterpret_cast<char*>(buf),48)) return fail("Truncated point data");
            for(size_t j=0;j<3;++j) { p.position[j]=f32(buf+4*j); p.normal[j]=f32(buf+12+4*j); p.base[j]=f32(buf+24+4*j); }
            p.roughness=f32(buf+36); p.metallic=f32(buf+40); p.radius=f32(buf+44);
            if(!finite(p.position,3) || !finite(p.normal,3) || !finite(p.base,3) ||
               !std::isfinite(p.roughness) || !std::isfinite(p.metallic) || !std::isfinite(p.radius) || p.radius<=0)
                return fail("Invalid NRU point");
        }
    } catch(...) { return fail("NRU bank allocation failed"); }
    bank=std::move(next); error.clear(); return true;
}
}
