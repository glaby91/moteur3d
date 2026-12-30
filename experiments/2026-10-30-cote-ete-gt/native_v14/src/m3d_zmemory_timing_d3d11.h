#pragma once
#include "m3d_engine.h"
#include <d3d11.h>
#include <wrl/client.h>
#include <array>
#include <cstdlib>
namespace m3d::zmemory {
// Native query ring: no Flush/Map/wait. Never label an older sample as the
// current frame. Capture metadata when submitted; skip when the ring is full.
class NativeTiming {
    using Query=Microsoft::WRL::ComPtr<ID3D11Query>;
    struct Slot {Query disjoint,pipeline;bool pipelineBegun=false,pipelineEnded=false;std::array<Query,5> tick;std::array<Query,2> depthTick;unsigned depthMarks=0;bool pending=false,complete=false;uint64_t epoch=0;ZMemoryGpuTiming meta{};};
    std::array<Slot,8> slots_{};
    ID3D11Device* device_=nullptr;uint64_t serial_=0,epoch_=1;
    Slot* acquire(ID3D11Device* d,ID3D11DeviceContext* c,float hour,V eye,int w,int h,uint64_t opticalPlan,ZMemoryGpuTiming& sample){
        if(!d||!c)return nullptr;
        if(device_!=d){slots_={};device_=d;++epoch_;serial_=0;}
        ++serial_;Slot* available=nullptr;
        for(auto& q:slots_){
            if(q.pending){
                D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dis{};
                HRESULT hr=c->GetData(q.disjoint.Get(),&dis,sizeof(dis),D3D11_ASYNC_GETDATA_DONOTFLUSH);
                if(hr==S_FALSE)continue;
                if(hr==S_OK&&q.complete&&q.epoch==epoch_&&!dis.Disjoint&&dis.Frequency){
                    UINT64 t[5]{};bool ready=true,failed=false;
                    for(unsigned i=0;i<5;++i){
                        hr=c->GetData(q.tick[i].Get(),&t[i],sizeof(t[i]),D3D11_ASYNC_GETDATA_DONOTFLUSH);
                        if(hr==S_FALSE){ready=false;break;}if(hr!=S_OK){failed=true;break;}
                    }
                    if(!ready)continue;
                    D3D11_QUERY_DATA_PIPELINE_STATISTICS pipe{};
                    bool pipeValid=false;
                    if(q.pipelineEnded){
                        const HRESULT phr=c->GetData(q.pipeline.Get(),&pipe,sizeof(pipe),D3D11_ASYNC_GETDATA_DONOTFLUSH);
                        if(phr==S_FALSE)continue;
                        pipeValid=phr==S_OK;
                    }
                    UINT64 depth[2]{};bool depthValid=false;
                    if(q.depthMarks==2u){
                        const HRESULT a=c->GetData(q.depthTick[0].Get(),&depth[0],sizeof(depth[0]),D3D11_ASYNC_GETDATA_DONOTFLUSH);
                        const HRESULT b=c->GetData(q.depthTick[1].Get(),&depth[1],sizeof(depth[1]),D3D11_ASYNC_GETDATA_DONOTFLUSH);
                        if(a==S_FALSE||b==S_FALSE)continue;
                        depthValid=a==S_OK&&b==S_OK&&depth[0]>=t[2]&&depth[1]>=depth[0]&&depth[1]<=t[3];
                    }
                    bool ordered=!failed;for(unsigned i=1;i<5;++i)ordered=ordered&&t[i]>=t[i-1];
                    if(ordered&&(!sample.valid||q.meta.frame>sample.frame)){
                        sample=q.meta;sample.valid=true;sample.age=serial_-sample.frame;const double k=1000./double(dis.Frequency);
                        sample.depthPrepassValid=depthValid;
                        if(depthValid)sample.depthPrepassMs=double(depth[1]-depth[0])*k;
                        sample.pipelineValid=pipeValid;
                        if(pipeValid){sample.iaVertices=pipe.IAVertices;sample.iaPrimitives=pipe.IAPrimitives;sample.vsInvocations=pipe.VSInvocations;sample.clipInvocations=pipe.CInvocations;sample.clipPrimitives=pipe.CPrimitives;sample.psInvocations=pipe.PSInvocations;}
                        sample.computeMs=double(t[1]-t[0])*k;sample.opticalMs=double(t[2]-t[1])*k;
                        sample.mainMs=double(t[3]-t[2])*k;sample.copyMs=double(t[4]-t[3])*k;sample.totalMs=double(t[4]-t[0])*k;
                    }
                }
                q.pending=false;
            }
            if(!available)available=&q;
        }
        if(!available||(serial_&3u)!=1u)return nullptr;
        auto& q=*available;D3D11_QUERY_DESC desc{};desc.Query=D3D11_QUERY_TIMESTAMP_DISJOINT;
        if(!q.disjoint&&FAILED(d->CreateQuery(&desc,q.disjoint.ReleaseAndGetAddressOf())))return nullptr;
        desc.Query=D3D11_QUERY_TIMESTAMP;
        for(auto& tick:q.tick)if(!tick&&FAILED(d->CreateQuery(&desc,tick.ReleaseAndGetAddressOf())))return nullptr;
        q.epoch=epoch_;q.meta={};q.meta.frame=serial_;q.meta.hour=hour;q.meta.eye[0]=eye.x;q.meta.eye[1]=eye.y;q.meta.eye[2]=eye.z;q.meta.width=w;q.meta.height=h;q.meta.opticalPlan=opticalPlan;
        q.pipelineBegun=false;q.pipelineEnded=false;q.depthMarks=0;
        if(std::getenv("CSE_WARP_LT2_PROFILE_MSAA")){
            desc.Query=D3D11_QUERY_TIMESTAMP;
            for(auto& tick:q.depthTick)if(!tick)d->CreateQuery(&desc,tick.ReleaseAndGetAddressOf());
        }
        if(std::getenv("CSE_WARP_LT2_PROFILE_MSAA")&&!q.pipeline){desc.Query=D3D11_QUERY_PIPELINE_STATISTICS;d->CreateQuery(&desc,q.pipeline.ReleaseAndGetAddressOf());}
        q.complete=false;c->Begin(q.disjoint.Get());c->End(q.tick[0].Get());return &q;
    }
public:
    void invalidate()noexcept{++epoch_;}
    class Scope{
        ID3D11DeviceContext* context_=nullptr;Slot* slot_=nullptr;uint32_t mask_=0;ZMemoryGpuTiming sample_{};
        void close(bool complete)noexcept{
            if(!slot_)return;
            if(slot_->pipelineBegun&&!slot_->pipelineEnded){context_->End(slot_->pipeline.Get());slot_->pipelineEnded=true;}
            context_->End(slot_->disjoint.Get());slot_->complete=complete&&mask_==31u;slot_->pending=true;slot_=nullptr;
        }
    public:
        Scope(NativeTiming& owner,ID3D11Device* d,ID3D11DeviceContext* c,bool enabled,float hour,V eye,int w,int h,uint64_t opticalPlan=0):context_(c){
            if(enabled){slot_=owner.acquire(d,c,hour,eye,w,h,opticalPlan,sample_);if(slot_)mask_=1u;}
        }
        Scope(const Scope&)=delete;Scope& operator=(const Scope&)=delete;
        ~Scope(){close(false);}
        void mark(unsigned i)noexcept{
            if(!slot_||i>=5u)return;
            if(i==3u&&slot_->pipelineBegun&&!slot_->pipelineEnded){context_->End(slot_->pipeline.Get());slot_->pipelineEnded=true;}
            context_->End(slot_->tick[i].Get());mask_|=1u<<i;
            if(i==2u&&slot_->pipeline&&!slot_->pipelineBegun){context_->Begin(slot_->pipeline.Get());slot_->pipelineBegun=true;}
        }
        // Only a single primary depth prepass is timed; repeated multires
        // passes invalidate this sample rather than silently undercounting.
        void depthBegin()noexcept{
            if(!slot_||!slot_->depthTick[0]||!slot_->depthTick[1])return;
            if(slot_->depthMarks){slot_->depthMarks=3;return;}
            context_->End(slot_->depthTick[0].Get());slot_->depthMarks=1;
        }
        void depthEnd()noexcept{
            if(slot_&&slot_->depthMarks==1){context_->End(slot_->depthTick[1].Get());slot_->depthMarks=2;}
        }
        void finish()noexcept{mark(4);close(true);}
        const ZMemoryGpuTiming& sample()const noexcept{return sample_;}
    };
};
}
