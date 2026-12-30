#pragma once
// Static, bounded local reflection captures. The owning renderer supplies the
// scene and light snapshot. Captures contain opaque scene geometry, no recursive
// reflections. Faces are stored in a texture array in +X,-X,+Y,-Y,+Z,-Z order.
#include "../m3d_engine.h"
#include <d3d11.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <vector>

namespace m3d::probes {
constexpr unsigned maxCount=3, faceSize=24;
struct alignas(16) Bindings {
    float eye[4]{},forward[4]{},right[4]{},up[4]{};
    float center[maxCount][4]{},extent[maxCount][4]{};
};
static_assert(sizeof(Bindings)==160,"probe constant layout");
inline V faceDirection(unsigned face,float u,float v) {
    switch(face) {
    case 0:return norm({1,-v,-u}); case 1:return norm({-1,-v,u});
    case 2:return norm({u,1,v}); case 3:return norm({u,-1,-v});
    case 4:return norm({u,-v,1}); default:return norm({-u,-v,-1});
    }
}
inline float decode(float c) {
    return c<=.04045f?c/12.92f:std::pow((c+.055f)/1.055f,2.4f);
}
inline V pigment(const Material& m) {
    if(!m.colorMip.empty()&&!m.colorMip.back().p.empty()) {
        const auto c=m.colorMip.back().p.front();
        return {decode(float((c>>16)&255)/255),decode(float((c>>8)&255)/255),decode(float(c&255)/255)};
    }
    if(!m.mip.empty()&&!m.mip.back().p.empty()) {
        const auto c=m.mip.back().p.front();
        return {decode(float(c>>11)/31),decode(float((c>>5)&63)/63),decode(float(c&31)/31)};
    }
    return {.22f,.22f,.22f};
}
class Capture {
    using Clock=std::chrono::steady_clock;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture_;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view_;
    ID3D11Device* device_=nullptr;
    uint64_t identity_=0,revision_=0,lightsRevision_=0;
    int lightKey_=0;
    Clock::time_point lastBake_{};
    std::array<V,maxCount> centers_{},extents_{};
    unsigned count_=0;
    double bakeMs_=0;
    bool baked_=false;
public:
    void invalidate() { identity_=0;count_=0;bakeMs_=0;baked_=false;view_.Reset();texture_.Reset();device_=nullptr; }
    unsigned count()const{return count_;}
    double bakeMs()const{return bakeMs_;}
    bool baked()const{return baked_;}
    ID3D11ShaderResourceView* view()const{return view_.Get();}
    Bindings bindings(const Camera& c,bool includeProbes=true)const {
        Bindings b;
        auto put=[](float* p,V v,float w){p[0]=v.x;p[1]=v.y;p[2]=v.z;p[3]=w;};
        put(b.eye,c.eye,includeProbes?float(count_):0.f);put(b.forward,c.f,0);put(b.right,c.r,0);put(b.up,c.u,0);
        if(includeProbes)for(unsigned i=0;i<count_;++i){put(b.center[i],centers_[i],0);put(b.extent[i],extents_[i],0);}
        return b;
    }
    bool update(ID3D11Device* device,const Scene& scene,V sun,float daylight,std::wstring& error) {
        baked_=false;
        if(!device||!scene.gpuCacheIdentity) {invalidate();return true;}
        if(device_!=device)invalidate();
        // Quantize lighting to avoid rebaking for every small change of the sun.
        const int lightKey=int(std::round(sun.x*8))*4096+int(std::round(sun.y*8))*128+
            int(std::round(sun.z*8))*8+int(std::round(daylight*4));
        const auto now=Clock::now();
        if(identity_==scene.gpuCacheIdentity&&view_) {
            if(revision_==scene.gpuCacheRevision&&lightsRevision_==scene.gpuLightsRevision&&lightKey_==lightKey)return true;
            // Keep the last capture briefly while objects or lighting move.
            if(now-lastBake_<std::chrono::seconds(2))return true;
        }
        const auto start=Clock::now();
        struct Candidate {V center,extent;double priority;};
        std::vector<Candidate> candidates;
        for(const auto& p:scene.opticalPlanes) {
            if(!(p.area>0))continue;
            const V span=p.hi-p.lo;
            const float size=clampf(length(span)*.75f,10.f,45.f);
            candidates.push_back({(p.lo+p.hi)*.5f+p.normal*.12f,{size,size*.65f,size},p.area});
        }
        std::stable_sort(candidates.begin(),candidates.end(),[](const Candidate& a,const Candidate& b){return a.priority>b.priority;});
        for(V p:scene.shadowFocusPoints)candidates.push_back({p+V{0,.8f,0},{18,12,18},0});
        std::array<V,maxCount> centers{},extents{};
        unsigned count=0;
        for(const auto& c:candidates) {
            bool isNearby=false;
            for(unsigned i=0;i<count;++i)if(length(c.center-centers[i])<6.f){isNearby=true;break;}
            if(!isNearby){centers[count]=c.center;extents[count]=c.extent;if(++count==maxCount)break;}
        }
        if(!count){invalidate();return true;}
        std::vector<float> pixels(size_t(count)*6*faceSize*faceSize*4);
        const V light=norm(sun);
        // Keep only nearby, influential local lights for each capture.
        std::array<std::vector<const Light*>,maxCount> localLights;
        for(unsigned probe=0;probe<count;++probe){
            auto& list=localLights[probe];
            auto score=[&](const Light* l){
                if(l->radius<=0||l->intensity<=0)return 0.f;
                const float edge=clampf(1-length(l->p-centers[probe])/l->radius,0.f,1.f);
                return edge*edge*l->intensity;
            };
            for(const auto& l:scene.lights)if(score(&l)>0)list.push_back(&l);
            std::stable_sort(list.begin(),list.end(),[&](const Light* a,const Light* b){return score(a)>score(b);});
            if(list.size()>16)list.resize(16);
        }
        for(unsigned probe=0;probe<count;++probe)for(unsigned face=0;face<6;++face)
        for(unsigned y=0;y<faceSize;++y)for(unsigned x=0;x<faceSize;++x) {
            const float u=2*(float(x)+.5f)/faceSize-1,v=2*(float(y)+.5f)/faceSize-1;
            const V dir=faceDirection(face,u,v);
            Hit hit;closest(scene,Ray{centers[probe],dir},hit,nullptr,true,-1,true,100.f);
            V color=V{.16f,.21f,.29f}*(.65f+.35f*clampf(dir.y,0.f,1.f));
            if(hit.id>=0&&hit.mat>=0&&size_t(hit.mat)<scene.mat.size()) {
                const auto& m=scene.mat[size_t(hit.mat)];
                V n=hit.n;if(dot(n,dir)>0)n=n*-1.f;
                float illumination=.20f;
                const float solar=std::max(0.f,dot(n,light))*clampf(daylight,0.f,1.f);
                if(solar>0){
                    Hit shadow;closest(scene,Ray{hit.p+n*.02f,light},shadow,nullptr,false,hit.id,true,100.f);
                    if(shadow.id<0)illumination+=.80f*solar;
                }
                V irradiance{illumination,illumination,illumination};
                for(const Light* l:localLights[probe]){
                    const V delta=l->p-hit.p;const float distance=length(delta);
                    if(distance<=.0001f||distance>=l->radius)continue;
                    const V dir=delta/distance;const float edge=1-distance/l->radius;
                    const float beam=zlight::angular(*l,dir*-1.f);
                    const float power=edge*edge*l->intensity*std::max(0.f,dot(n,dir))*.27f*
                        beam*zlight::authoredScale(*l);
                    irradiance=irradiance+l->color*power;
                }
                const V albedo=pigment(m);
                color=V{albedo.x*irradiance.x,albedo.y*irradiance.y,albedo.z*irradiance.z}+
                    m.emissionColor*std::max(0.f,m.emissionIntensity);
            }
            const size_t at=(((size_t(probe)*6+face)*faceSize+y)*faceSize+x)*4;
            pixels[at]=color.x;pixels[at+1]=color.y;pixels[at+2]=color.z;pixels[at+3]=1;
        }
        D3D11_TEXTURE2D_DESC desc{};desc.Width=faceSize;desc.Height=faceSize;desc.MipLevels=1;
        desc.ArraySize=count*6;desc.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;desc.SampleDesc.Count=1;
        desc.Usage=D3D11_USAGE_IMMUTABLE;desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        std::vector<D3D11_SUBRESOURCE_DATA> data(count*6);
        for(unsigned i=0;i<count*6;++i) {
            data[i].pSysMem=pixels.data()+size_t(i)*faceSize*faceSize*4;
            data[i].SysMemPitch=faceSize*4*sizeof(float);
        }
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
        if(FAILED(device->CreateTexture2D(&desc,data.data(),&texture))||
           FAILED(device->CreateShaderResourceView(texture.Get(),nullptr,&view))) {
            error=L"Sondes de réflexion locales indisponibles.";return false;
        }
        texture_=texture;view_=view;device_=device;identity_=scene.gpuCacheIdentity;
        revision_=scene.gpuCacheRevision;lightsRevision_=scene.gpuLightsRevision;
        lightKey_=lightKey;centers_=centers;extents_=extents;count_=count;
        lastBake_=now;baked_=true;bakeMs_=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        return true;
    }
};
}
