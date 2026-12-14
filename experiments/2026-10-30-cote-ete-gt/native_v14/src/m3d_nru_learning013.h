#pragma once
#include "m3d_static_geometry_prepare.h"
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <chrono>
#include <system_error>
namespace m3d::nru013 {
namespace fs=std::filesystem;
constexpr size_t maxVertices=12000000,chunkVertices=12288;
inline bool enabled(){const char* v=std::getenv("CSE_WARP_NRU_DX11");return v&&std::strcmp(v,"1")==0;}
inline fs::path directory(){
#ifdef _WIN32
    if(const wchar_t* p=_wgetenv(L"CSE_WARP_NRU_CACHE"))return fs::path(p);
#endif
    if(const char* p=std::getenv("CSE_WARP_NRU_CACHE"))return fs::path(p);
    return {};
}
inline uint64_t fingerprint(const void* ptr,size_t n){
    const auto* p=static_cast<const unsigned char*>(ptr);
    uint64_t h=14695981039346656037ull;
    for(size_t i=0;i<n;++i){h^=p[i];h*=1099511628211ull;}return h;
}
inline void put(std::ostream& f,uint64_t v,unsigned n){for(unsigned i=0;i<n;++i)f.put(char(v>>(8*i)));}
inline bool get(std::istream& f,uint64_t& v,unsigned n){v=0;for(unsigned i=0;i<n;++i){int x=f.get();if(x==EOF)return false;v|=uint64_t(unsigned(x))<<(8*i);}return true;}
struct Pattern {std::vector<uint32_t> indices;uint32_t unique=0;};
template<class V> Pattern learn(const std::vector<V>& source){
    Pattern p;p.indices.reserve(source.size());
    // Bounded working dictionary per consecutive mesh block. Original
    // vertex/triangle order never changes; no welding across attributes.
    for(size_t start=0;start<source.size();start+=chunkVertices){
        const size_t end=std::min(start+chunkVertices,source.size());
        std::unordered_map<uint64_t,std::vector<uint32_t>> table;
        std::vector<size_t> representative;
        table.reserve(end-start);representative.reserve(end-start);
        uint32_t base=p.unique;
        for(size_t i=start;i<end;++i){
            auto& chain=table[static_geometry::hashVertex(source[i])];
            uint32_t local=uint32_t(representative.size());
            for(auto candidate:chain)if(static_geometry::sameVertex(source[representative[candidate]],source[i])){local=candidate;break;}
            if(local==representative.size()){chain.push_back(local);representative.push_back(i);++p.unique;}
            p.indices.push_back(base+local);
        }
    }return p;
}
inline bool load(const fs::path& path,size_t n,size_t stride,uint64_t hash,Pattern& p){
    std::error_code ec;
    if(fs::file_size(path,ec)!=28ull+4ull*n||ec)return false;
    std::ifstream f(path,std::ios::binary);char magic[4]{};f.read(magic,4);
    uint64_t count=0,s=0,h=0,u=0;
    if(!f||std::memcmp(magic,"NRI3",4)||!get(f,count,8)||!get(f,s,4)||!get(f,h,8)||!get(f,u,4)||count!=n||s!=stride||h!=hash||u>n)return false;
    Pattern candidate;candidate.unique=uint32_t(u);candidate.indices.resize(n);
    for(auto& i:candidate.indices){uint64_t x;if(!get(f,x,4)||x>=u)return false;i=uint32_t(x);}
    if(f.peek()!=EOF)return false;
    p=std::move(candidate);return true;
}
inline void save(const fs::path& path,size_t n,size_t stride,uint64_t hash,const Pattern& p){
    if(path.empty())return;
    std::error_code ec;fs::create_directories(path.parent_path(),ec);if(ec)return;
    const auto tmp=path.string()+".tmp."+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    std::ofstream f(tmp,std::ios::binary);f.write("NRI3",4);put(f,n,8);put(f,stride,4);put(f,hash,8);put(f,p.unique,4);
    for(auto i:p.indices)put(f,i,4);
    f.close();if(f){fs::rename(tmp,path,ec);}fs::remove(tmp,ec);
}
template<class V> bool reconstruct(const std::vector<V>& source,const Pattern& p,static_geometry::PreparedMesh<V>& out){
    if(p.indices.size()!=source.size()||p.unique>source.size())return false;
    // Validate every incoming vertex before accepting learned indices. A
    // corrupt/hostile bank cannot change geometry, even on hash collision.
    std::vector<V> vertices;vertices.reserve(p.unique);
    for(size_t i=0;i<source.size();++i){
        auto index=p.indices[i];
        if(index==vertices.size())vertices.push_back(source[i]);
        else if(index>=vertices.size()||!static_geometry::sameVertex(vertices[index],source[i]))return false;
    }
    if(vertices.size()!=p.unique)return false;
    out.vertices=std::move(vertices);return true;
}
template<class V> static_geometry::PreparedMesh<V> prepare(const std::vector<V>& source){
    auto raw=static_geometry::prepareStaticMesh(source,false);
    if(!raw.valid||source.empty()||source.size()>maxVertices)return raw;
    try{
        const auto started=std::chrono::steady_clock::now();
        const auto dir=directory();const auto hash=fingerprint(source.data(),source.size()*sizeof(V));
        const auto path=dir.empty()?fs::path{}:dir/(std::to_string(hash)+"-"+std::to_string(sizeof(V))+".nri3");
        Pattern p;bool cached=!path.empty()&&load(path,source.size(),sizeof(V),hash,p);
        if(!cached)p=learn(source);
        auto useful=[&](){return uint64_t(p.unique)*sizeof(V)+uint64_t(source.size())*4<=uint64_t(source.size())*sizeof(V)*85/100;};
        if(!useful()){std::clog<<"NRU013 raw: insufficient memory benefit\n";return raw;}
        static_geometry::PreparedMesh<V> result;
        if(!reconstruct(source,p,result)){
            cached=false;p=learn(source);
            if(!useful()||!reconstruct(source,p,result))return raw;
        }
        if(!cached&&!path.empty())save(path,source.size(),sizeof(V),hash,p);
        result.indices=std::move(p.indices);result.sourceVertexCount=source.size();result.sourceTriangleCount=source.size()/3;
        result.uniqueVertexCount=result.vertices.size();result.indexedPreparationEnabled=true;result.valid=true;
        std::clog<<"NRU013 "<<(cached?"reused":"learned")<<" source="<<source.size()<<" unique="<<result.uniqueVertexCount
            <<" raw_bytes="<<source.size()*sizeof(V)<<" indexed_bytes="<<result.vertices.size()*sizeof(V)+result.indices.size()*4
            <<" ms="<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-started).count()<<'\n';
        return result;
    }catch(const std::exception&){return raw;}
}
}
