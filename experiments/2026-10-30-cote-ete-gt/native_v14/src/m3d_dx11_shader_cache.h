#pragma once
// Exact, bounded in-process shader bytecode cache. No GPU device references,
// filesystem reads, hash collisions, or reuse across different compile options.
#if defined(_WIN32)
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <utility>
namespace m3d::dx11 {
inline bool startupProfile() noexcept {
    const char* s=std::getenv("M3D_V17_LT_STARTUP_PROFILE");
    return s&&std::strcmp(s,"1")==0;
}
struct StartupTimer {
    using Clock=std::chrono::steady_clock;
    const char* stage; bool enabled; Clock::time_point start;
    explicit StartupTimer(const char* label,bool active=true):stage(label),enabled(active&&startupProfile()),start(enabled?Clock::now():Clock::time_point{}){}
    ~StartupTimer(){if(enabled){const double ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        std::fprintf(stderr,"[WARP startup] %s ms=%.3f\n",stage,ms);}}
};
inline HRESULT compileCached(LPCVOID source,SIZE_T length,LPCSTR name,const D3D_SHADER_MACRO* macros,
    ID3DInclude* include,LPCSTR entry,LPCSTR target,UINT flags1,UINT flags2,ID3DBlob** code,ID3DBlob** diagnostics){
    const char* off=std::getenv("M3D_V17_DISABLE_SHADER_BYTECODE_CACHE");
    if(include||!source||!code||!entry||!target||(off&&std::strcmp(off,"1")==0))
        return D3DCompile(source,length,name,macros,include,entry,target,flags1,flags2,code,diagnostics);
    using Microsoft::WRL::ComPtr;
    struct Entry { ComPtr<ID3DBlob> code,diagnostics; HRESULT result=S_OK; };
    struct Cache { std::map<std::string,Entry> entries; size_t bytes=0; };
    static thread_local Cache cache;
    constexpr size_t budget=32u*1024u*1024u;
    std::string key;
    try {
        // Length prefixes distinguish embedded NULs and all macro boundaries.
        auto append=[&](const char* data,size_t n){key.append(reinterpret_cast<const char*>(&n),sizeof(n));if(n)key.append(data,n);};
        auto str=[&](const char* s){const bool present=s!=nullptr;append(reinterpret_cast<const char*>(&present),sizeof(present));if(s)append(s,std::strlen(s));};
        append(static_cast<const char*>(source),length);str(name);str(entry);str(target);
        append(reinterpret_cast<const char*>(&flags1),sizeof(flags1));append(reinterpret_cast<const char*>(&flags2),sizeof(flags2));
        const bool wantsDiagnostics=diagnostics!=nullptr;
        append(reinterpret_cast<const char*>(&wantsDiagnostics),sizeof(wantsDiagnostics));
        if(macros)for(const auto* m=macros;m->Name;++m){str(m->Name);str(m->Definition);}
        const auto found=cache.entries.find(key);
        if(found!=cache.entries.end()){
            if(startupProfile())std::fprintf(stderr,"[WARP startup] shader %s cache=hit\n",entry);
            const auto& hit=found->second;
            const HRESULT copied=hit.code.CopyTo(code);
            if(FAILED(copied))return copied;
            if(diagnostics){*diagnostics=nullptr;if(hit.diagnostics)hit.diagnostics.CopyTo(diagnostics);}
            return hit.result;
        }
    } catch(...) { key.clear(); }
    const bool profiling=startupProfile();
    const auto start=profiling?StartupTimer::Clock::now():StartupTimer::Clock::time_point{};
    const HRESULT hr=D3DCompile(source,length,name,macros,include,entry,target,flags1,flags2,code,diagnostics);
    if(profiling)std::fprintf(stderr,"[WARP startup] shader %s cache=miss ms=%.3f\n",entry,
        std::chrono::duration<double,std::milli>(StartupTimer::Clock::now()-start).count());
    // Cache only successful compilations, including their optional warning blob.
    if(SUCCEEDED(hr)&&*code&&!key.empty()){
        try {
            const size_t n=(*code)->GetBufferSize();
            const size_t d=diagnostics&&*diagnostics?(*diagnostics)->GetBufferSize():0u;
            if(n<=budget&&d<=budget-n&&key.size()<=budget-n-d){
                const size_t cost=n+d+key.size();
                if(cache.bytes>budget-cost){cache.entries.clear();cache.bytes=0;}
                Entry entryValue;entryValue.code=*code;entryValue.result=hr;
                if(diagnostics&&*diagnostics)entryValue.diagnostics=*diagnostics;
                const auto added=cache.entries.emplace(std::move(key),std::move(entryValue));
                if(added.second)cache.bytes+=cost;
            }
        } catch(...) {} // Cache is optional; the original compiled result remains valid.
    }
    return hr;
}
}
#endif
