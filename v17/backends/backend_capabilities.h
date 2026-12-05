#pragma once

// Backend capability and tuning policy shared by renderer-facing modules.
// Hard limits describe what the active device/backend can accept. Preferences
// are hints from measurement and never make an unsupported path legal.
#include <array>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace cse::backends::capability {

enum Feature : uint32_t {
    Raster = 1u << 0,
    Compute = 1u << 1,
    RayTracing = 1u << 2,
    Float16Arithmetic = 1u << 3,
    Float32Arithmetic = 1u << 4
};
inline constexpr uint32_t knownFeatures = Raster|Compute|RayTracing|
    Float16Arithmetic|Float32Arithmetic;

enum class ShadowFormat : uint8_t { None, UNorm8, UNorm16, Float16, Float32 };
constexpr uint8_t shadowFormatBit(ShadowFormat f) noexcept {
    switch(f){
    case ShadowFormat::UNorm8:return 1u<<0;
    case ShadowFormat::UNorm16:return 1u<<1;
    case ShadowFormat::Float16:return 1u<<2;
    case ShadowFormat::Float32:return 1u<<3;
    default:return 0;
    }
}
constexpr unsigned shadowFormatBits(ShadowFormat f) noexcept {
    switch(f){
    case ShadowFormat::UNorm8:return 8;
    case ShadowFormat::UNorm16:case ShadowFormat::Float16:return 16;
    case ShadowFormat::Float32:return 32;
    default:return 0;
    }
}

enum class TextureFormat : uint8_t { None, RGBA8, BC1, BC3, BC5, BC7, ETC2, ASTC4x4 };
constexpr uint32_t textureFormatBit(TextureFormat f) noexcept {
    const auto value=static_cast<unsigned>(f);
    return value>0&&value<=7?uint32_t(1u<<(value-1)):0;
}
constexpr bool compressed(TextureFormat f) noexcept {
    return f!=TextureFormat::None&&f!=TextureFormat::RGBA8;
}
inline constexpr uint32_t knownTextureFormats=(1u<<7)-1u;

struct Profile {
    std::string_view key{}; // backend family + device profile identifier
    uint32_t supportedFeatures=0; // hard capabilities queried from the active device
    uint32_t preferredFeatures=0; // measured preference; always a subset of support
    uint8_t supportedShadowFormats=0;
    ShadowFormat preferredShadowFormat=ShadowFormat::None;
    uint32_t supportedTextureFormats=0;
    std::array<TextureFormat,7> texturePreferenceOrder{};
    uint8_t texturePreferenceCount=0;
    uint32_t maxRenderWidth=0,maxRenderHeight=0;
    uint16_t maxWorkgroupX=0,maxWorkgroupY=0;
    uint16_t preferredWorkgroupX=0,preferredWorkgroupY=0; // hint, clamped to device limits
};

struct Request {
    uint32_t width=1,height=1;
    bool wantRayTracing=false;
    bool requireRayTracing=false;
    bool wantShadows=true;
    bool requireShadows=false;
    unsigned minimumShadowBits=0;
    bool preferCompressedTextures=true;
    bool requireCompressedTextures=false;
    bool requireTextures=true;
};

enum class Error : uint8_t {
    None, InvalidProfile, InvalidRequest, RayTracingUnsupported,
    ShadowUnsupported, ShadowPrecisionUnavailable, TextureUnsupported,
    CompressedTextureUnsupported
};

struct Plan {
    bool ok=false;
    Error error=Error::None;
    uint32_t width=0,height=0;
    uint32_t preferredFeatures=0;
    bool resolutionReduced=false;
    bool rayTracing=false,rayTracingFallback=false;
    bool shadows=false,shadowFallback=false,shadowPrecisionReduced=false;
    ShadowFormat shadowFormat=ShadowFormat::None;
    TextureFormat textureFormat=TextureFormat::None;
    bool textureFallback=false;
    uint16_t workgroupX=0,workgroupY=0;
};

constexpr bool supports(const Profile& p,Feature f) noexcept {
    return (p.supportedFeatures&static_cast<uint32_t>(f))!=0;
}
constexpr bool supports(const Profile& p,ShadowFormat f) noexcept {
    return (p.supportedShadowFormats&shadowFormatBit(f))!=0;
}
constexpr bool supports(const Profile& p,TextureFormat f) noexcept {
    return (p.supportedTextureFormats&textureFormatBit(f))!=0;
}

inline bool validProfile(const Profile& p) noexcept {
    if(p.key.empty()||p.supportedFeatures&~knownFeatures||
       p.preferredFeatures&~p.supportedFeatures||
       p.supportedShadowFormats&~uint8_t(0x0f)||
       p.supportedTextureFormats&~knownTextureFormats||
       p.texturePreferenceCount>p.texturePreferenceOrder.size()||
       !p.maxRenderWidth||!p.maxRenderHeight)return false;
    if(p.preferredShadowFormat!=ShadowFormat::None&&!supports(p,p.preferredShadowFormat))return false;
    if((p.supportedFeatures&Compute)&&(!p.maxWorkgroupX||!p.maxWorkgroupY||
       !p.preferredWorkgroupX||!p.preferredWorkgroupY))return false;
    for(size_t i=0;i<p.texturePreferenceCount;++i){
        const auto f=p.texturePreferenceOrder[i];
        if(f==TextureFormat::None||!textureFormatBit(f))return false;
        for(size_t j=0;j<i;++j)if(p.texturePreferenceOrder[j]==f)return false;
    }
    return true;
}

namespace detail {
inline constexpr std::array<ShadowFormat,4> shadowOrder{{
    ShadowFormat::UNorm8,ShadowFormat::UNorm16,ShadowFormat::Float16,ShadowFormat::Float32}};
inline constexpr std::array<TextureFormat,7> defaultTextureOrder{{
    TextureFormat::BC7,TextureFormat::ASTC4x4,TextureFormat::ETC2,
    TextureFormat::BC3,TextureFormat::BC5,TextureFormat::BC1,TextureFormat::RGBA8}};
inline TextureFormat chooseTexture(const Profile& p,bool onlyCompressed) noexcept {
    const auto count=p.texturePreferenceCount?p.texturePreferenceCount:defaultTextureOrder.size();
    for(size_t i=0;i<count;++i){
        const auto f=p.texturePreferenceCount?p.texturePreferenceOrder[i]:defaultTextureOrder[i];
        if(supports(p,f)&&(!onlyCompressed||compressed(f)))return f;
    }
    return TextureFormat::None;
}
inline ShadowFormat lowestAtLeast(const Profile& p,unsigned minBits) noexcept {
    for(const auto f:shadowOrder)
        if(supports(p,f)&&shadowFormatBits(f)>=minBits)return f;
    return ShadowFormat::None;
}
inline ShadowFormat highestAvailable(const Profile& p) noexcept {
    for(auto i=shadowOrder.rbegin();i!=shadowOrder.rend();++i)
        if(supports(p,*i))return *i;
    return ShadowFormat::None;
}
}

inline Plan resolve(const Profile& p,const Request& r) noexcept {
    Plan out;
    if(!validProfile(p)){out.error=Error::InvalidProfile;return out;}
    if(!r.width||!r.height||r.minimumShadowBits>32||
       (r.requireRayTracing&&!r.wantRayTracing)||
       (r.requireShadows&&!r.wantShadows)||
       (r.requireCompressedTextures&&!r.requireTextures)){
        out.error=Error::InvalidRequest;return out;
    }
    out.width=r.width;out.height=r.height;
    if(r.width>p.maxRenderWidth||r.height>p.maxRenderHeight){
        const double scale=std::min(double(p.maxRenderWidth)/double(r.width),
                                    double(p.maxRenderHeight)/double(r.height));
        out.width=static_cast<uint32_t>(double(r.width)*scale);
        out.height=static_cast<uint32_t>(double(r.height)*scale);
        if(out.width>p.maxRenderWidth)out.width=p.maxRenderWidth;
        if(out.height>p.maxRenderHeight)out.height=p.maxRenderHeight;
        if(!out.width)out.width=1;
        if(!out.height)out.height=1;
        out.resolutionReduced=true;
    }
    const bool hasRayTracing=supports(p,RayTracing);
    if(r.requireRayTracing&&!hasRayTracing){out.error=Error::RayTracingUnsupported;return out;}
    out.rayTracing=r.wantRayTracing&&hasRayTracing;
    out.rayTracingFallback=r.wantRayTracing&&!hasRayTracing;

    if(r.wantShadows){
        const unsigned minBits=r.minimumShadowBits;
        if(p.preferredShadowFormat!=ShadowFormat::None&&
           shadowFormatBits(p.preferredShadowFormat)>=minBits){
            out.shadowFormat=p.preferredShadowFormat;
        }else{
            out.shadowFormat=detail::lowestAtLeast(p,minBits);
        }
        if(out.shadowFormat==ShadowFormat::None){
            if(r.requireShadows){out.error=p.supportedShadowFormats?Error::ShadowPrecisionUnavailable:Error::ShadowUnsupported;return out;}
            out.shadowFallback=true;
            out.shadowFormat=detail::highestAvailable(p);
            if(out.shadowFormat==ShadowFormat::None){out.shadows=false;}
            else {out.shadows=true;out.shadowPrecisionReduced=true;}
        }else out.shadows=true;
    }

    if(r.requireTextures||r.requireCompressedTextures){
        const auto f=detail::chooseTexture(p,r.preferCompressedTextures||r.requireCompressedTextures);
        if(f!=TextureFormat::None)out.textureFormat=f;
        else if(r.requireCompressedTextures){out.error=Error::CompressedTextureUnsupported;return out;}
        else if(r.requireTextures){out.textureFormat=detail::chooseTexture(p,false);}
        if(out.textureFormat==TextureFormat::None&&r.requireTextures){
            out.error=Error::TextureUnsupported;return out;
        }
        out.textureFallback=(r.preferCompressedTextures&&!compressed(out.textureFormat));
    }
    if(supports(p,Compute)){
        out.workgroupX=p.preferredWorkgroupX<p.maxWorkgroupX?p.preferredWorkgroupX:p.maxWorkgroupX;
        out.workgroupY=p.preferredWorkgroupY<p.maxWorkgroupY?p.preferredWorkgroupY:p.maxWorkgroupY;
    }
    out.preferredFeatures=p.preferredFeatures& p.supportedFeatures;
    out.ok=true;return out;
}

} // namespace cse::backends::capability
