#pragma once
// Exact in-process and persistent DXBC cache, keyed by source, macros, flags and compiler binary.
// A missing, corrupt or incompatible entry always falls back to D3DCompile.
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
// Qt keyword macros must not leak into native LT2 structures (notably slots).
#pragma push_macro("slots")
#pragma push_macro("signals")
#pragma push_macro("emit")
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtEndian>
#pragma pop_macro("emit")
#pragma pop_macro("signals")
#pragma pop_macro("slots")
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
namespace disk_shader {
constexpr qsizetype maxBytes=32*1024*1024;
inline QByteArray digest(const QByteArray& p){return QCryptographicHash::hash(p,QCryptographicHash::Sha256);}
inline QByteArray compilerIdentity(){
    static const QByteArray id=[]{
        HMODULE module=GetModuleHandleW(L"d3dcompiler_47.dll");
        if(!module)return QByteArray{};
        wchar_t path[32768];const DWORD n=GetModuleFileNameW(module,path,DWORD(sizeof(path)/sizeof(path[0])));
        if(!n||n>=sizeof(path)/sizeof(path[0]))return QByteArray{};
        QFile f(QString::fromWCharArray(path,int(n)));QCryptographicHash h(QCryptographicHash::Sha256);
        if(!f.open(QIODevice::ReadOnly)||!h.addData(&f))return QByteArray{};
        return h.result();
    }();return id;
}
inline QByteArray cacheKey(const std::string& exact){
    if(exact.empty()||exact.size()>size_t(maxBytes)||qEnvironmentVariableIntValue("M3D_V17_DISABLE_SHADER_DISK_CACHE")==1)return {};
    const auto identity=compilerIdentity();if(identity.size()!=32)return {};
    QCryptographicHash h(QCryptographicHash::Sha256);h.addData(QByteArrayLiteral("CSE-DXBC-001"));h.addData(identity);
    h.addData(QByteArray::fromRawData(exact.data(),qsizetype(exact.size())));return h.result();
}
inline QString userDirectory(){
    const QString custom=qEnvironmentVariable("M3D_V17_SHADER_CACHE_DIR");if(!custom.isEmpty())return custom;
    const auto root=QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return root.isEmpty()?QString{}:QDir(root).filePath(QStringLiteral("CSE WARP/V17/shader-bytecode"));
}
inline QString filename(const QByteArray& key){return QString::fromLatin1(key.toHex())+QStringLiteral(".dxbcache");}
inline bool loadFile(const QString& path,const QByteArray& hash,const std::string& exact,ID3DBlob** code,ID3DBlob** diagnostics){
    QFile f(path);if(!f.open(QIODevice::ReadOnly)||f.size()<83||f.size()>maxBytes)return false;
    const QByteArray record=f.readAll();if(record.size()!=f.size())return false;
    const QByteArray body=record.left(record.size()-32);
    if(body.size()<51||!body.startsWith("WDXBC01")||body.mid(7,32)!=hash||digest(body)!=record.right(32))return false;
    const auto* p=reinterpret_cast<const uchar*>(body.constData()+39);
    const quint32 k=qFromLittleEndian<quint32>(p),n=qFromLittleEndian<quint32>(p+4),d=qFromLittleEndian<quint32>(p+8);
    if(k!=exact.size()||n<4||quint64(51)+k+n+d!=quint64(body.size())||
       std::memcmp(body.constData()+51,exact.data(),k)!=0||
       std::memcmp(body.constData()+51+k,"DXBC",4)!=0)return false;
    Microsoft::WRL::ComPtr<ID3DBlob> blob,warnings;
    if(FAILED(D3DCreateBlob(n,blob.GetAddressOf())))return false;
    std::memcpy(blob->GetBufferPointer(),body.constData()+51+k,n);
    if(d&&diagnostics){if(FAILED(D3DCreateBlob(d,warnings.GetAddressOf())))return false;
        std::memcpy(warnings->GetBufferPointer(),body.constData()+51+k+n,d);}
    *code=blob.Detach();if(diagnostics)*diagnostics=warnings.Detach();return true;
}
inline bool load(const QByteArray& hash,const std::string& exact,ID3DBlob** code,ID3DBlob** diagnostics){
    if(hash.isEmpty())return false;
    const auto user=userDirectory();if(!user.isEmpty()&&loadFile(QDir(user).filePath(filename(hash)),hash,exact,code,diagnostics))return true;
    if(QCoreApplication::instance()){
        const auto bundled=QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("shader-bytecode/")+filename(hash));
        if(loadFile(bundled,hash,exact,code,diagnostics))return true;
    }
    return false;
}
inline void store(const QByteArray& hash,const std::string& exact,ID3DBlob* code,ID3DBlob* diagnostics){
    if(hash.isEmpty()||!code)return;
    const size_t n=code->GetBufferSize(),d=diagnostics?diagnostics->GetBufferSize():0;
    if(n<4||n>size_t(maxBytes)||d>size_t(maxBytes)||exact.size()+n+d+83>size_t(maxBytes))return;
    if(std::memcmp(code->GetBufferPointer(),"DXBC",4)!=0)return;
    const auto root=userDirectory();if(root.isEmpty()||!QDir().mkpath(root))return;
    QByteArray body("WDXBC01",7);body+=hash;
    char sizes[12];qToLittleEndian(quint32(exact.size()),reinterpret_cast<uchar*>(sizes));qToLittleEndian(quint32(n),reinterpret_cast<uchar*>(sizes+4));qToLittleEndian(quint32(d),reinterpret_cast<uchar*>(sizes+8));
    body.append(sizes,12);body.append(exact.data(),qsizetype(exact.size()));
    body.append(static_cast<const char*>(code->GetBufferPointer()),qsizetype(n));
    if(d)body.append(static_cast<const char*>(diagnostics->GetBufferPointer()),qsizetype(d));
    body+=digest(body);
    QSaveFile file(QDir(root).filePath(filename(hash)));
    if(file.open(QIODevice::WriteOnly)&&file.write(body)==body.size())file.commit();
    const auto files=QDir(root).entryInfoList({QStringLiteral("*.dxbcache")},QDir::Files,QDir::Time|QDir::Reversed);
    qint64 total=0;for(const auto& f:files)total+=f.size();
    for(const auto& f:files){if(total<=512ll*1024*1024)break;if(QFile::remove(f.absoluteFilePath()))total-=f.size();}
}
}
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
    QByteArray persistentKey;
    bool diskHit=false;
    try {persistentKey=disk_shader::cacheKey(key);diskHit=disk_shader::load(persistentKey,key,code,diagnostics);}
    catch(...) {persistentKey.clear();}
    const bool profiling=startupProfile();
    const auto start=profiling?StartupTimer::Clock::now():StartupTimer::Clock::time_point{};
    const HRESULT hr=diskHit?S_OK:D3DCompile(source,length,name,macros,include,entry,target,flags1,flags2,code,diagnostics);
    if(profiling)std::fprintf(stderr,"[WARP startup] shader %s cache=%s ms=%.3f\n",entry,diskHit?"disk-hit":"miss",
        std::chrono::duration<double,std::milli>(StartupTimer::Clock::now()-start).count());
    if(!diskHit&&hr==S_OK&&*code){try{disk_shader::store(persistentKey,key,*code,diagnostics?*diagnostics:nullptr);}catch(...){}}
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
