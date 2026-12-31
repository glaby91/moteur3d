#pragma once
#include "latest_preparation.h"
#include "../../engine/render/temporal_contract.h"
#include <cstdlib>
#include "m3d_engine.h"
#include "src/m3d_v16_bridge.h"
#include "src/m3d_lt2_visibility.h"
#include "src/m3d_lt25_upload_memo.h"
#include <array>
#include <cmath>

namespace cse::lt2 {
// Exact camera values plus an immutable chunk catalogue. No UI, mutable scene,
// global lighting state, D3D context or GPU data reaches the preparation worker.
struct CameraKey {
    uint64_t generation=0;
    int width=0,height=0;
    std::array<float,7> pose{};
    std::shared_ptr<const m3d::lt2::Catalogue> catalogue;
    std::shared_ptr<const m3d::lt2::OpticalProvider> optical;
    int lumaProfile=0;
    bool operator==(const CameraKey& b)const noexcept{
        return lumaProfile==b.lumaProfile&&generation==b.generation&&width==b.width&&height==b.height&&pose==b.pose&&catalogue==b.catalogue&&optical==b.optical;
    }
    bool valid()const noexcept{
        if(width<=0||height<=0)return false;
        for(float x:pose)if(!std::isfinite(x))return false;
        return pose[0]!=pose[3]||pose[1]!=pose[4]||pose[2]!=pose[5];
    }
    static CameraKey from(const m3d::v16::CameraPreset& p,int w,int h,uint64_t g,
                          std::shared_ptr<const m3d::lt2::Catalogue> catalogue={},
                          std::shared_ptr<const m3d::lt2::OpticalProvider> optical={},int profile=0){
        return {g,w,h,{p.eye.x,p.eye.y,p.eye.z,p.target.x,p.target.y,p.target.z,p.fov},std::move(catalogue),std::move(optical),profile};
    }
};
struct PrepareCamera {
    m3d::lt2::PreparedFrame operator()(const CameraKey& k)const {
        m3d::v16::CameraPreset p{};
        p.eye={k.pose[0],k.pose[1],k.pose[2]};
        p.target={k.pose[3],k.pose[4],k.pose[5]};p.fov=k.pose[6];
        const auto camera=m3d::v16::makeCamera(p,k.width,k.height);
        // Experimental LT2.5.002: one exact mask cache per preparation worker.
        // Optical provider remains independent, including its lock history.
        const bool memoEnabled=k.lumaProfile?k.lumaProfile==25:m3d::lt25::optionEnabled("CSE_WARP_LT25_VISIBILITY_MEMO");
        const bool movingEnabled=!k.lumaProfile&&[](){const char* v=std::getenv("CSE_WARP_LT25_FAST_VISIBILITY_012");return v&&v[0]=='1'&&v[1]=='\0';}();
        auto frame=[&] {
            if(!memoEnabled&&!movingEnabled)return m3d::lt2::prepare(camera,k.catalogue);
            thread_local cse::warp::temporal::VisibilityMemo<m3d::lt2::PreparedFrame,m3d::lt2::Catalogue> memo;
            auto build=[&](const auto& cam,const auto& catalogue){
                if(movingEnabled){thread_local m3d::lt2::MovingVisibility moving;return moving.prepare(cam,catalogue);}
                return m3d::lt2::prepare(cam,catalogue);
            };
            bool hit=false;
            auto value=memo.prepare(camera,k.catalogue,m3d::lt2::sameCamera,build,&hit);
            value.lt25MemoHit=hit;return value;
        }();
        if(k.optical&&k.optical->prepare){
            try {frame.optical=k.optical->prepare(frame.camera,k.width,k.height);}
            catch(...) { /* optical miss: exact synchronous fallback */ }
        }
        return frame;
    }
};
using CameraPreparation=LatestPreparation<CameraKey,m3d::lt2::PreparedFrame,PrepareCamera>;
}
