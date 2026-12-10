#pragma once
#include "latest_preparation.h"
#include "m3d_engine.h"
#include "src/m3d_v16_bridge.h"
#include <array>
#include <cmath>

namespace cse::lt2 {
// Only the exact values read by makeCamera. No UI, scene pointer, global
// lighting state, D3D context or GPU data can reach the preparation worker.
struct CameraKey {
    uint64_t generation=0;
    int width=0,height=0;
    std::array<float,7> pose{};
    bool operator==(const CameraKey& b)const noexcept{
        return generation==b.generation&&width==b.width&&height==b.height&&pose==b.pose;
    }
    bool valid()const noexcept{
        if(width<=0||height<=0)return false;
        for(float x:pose)if(!std::isfinite(x))return false;
        return pose[0]!=pose[3]||pose[1]!=pose[4]||pose[2]!=pose[5];
    }
    static CameraKey from(const m3d::v16::CameraPreset& p,int w,int h,uint64_t g){
        return {g,w,h,{p.eye.x,p.eye.y,p.eye.z,p.target.x,p.target.y,p.target.z,p.fov}};
    }
};
struct PrepareCamera {
    m3d::Camera operator()(const CameraKey& k)const {
        m3d::v16::CameraPreset p{};
        p.eye={k.pose[0],k.pose[1],k.pose[2]};
        p.target={k.pose[3],k.pose[4],k.pose[5]};p.fov=k.pose[6];
        return m3d::v16::makeCamera(p,k.width,k.height);
    }
};
using CameraPreparation=LatestPreparation<CameraKey,m3d::Camera,PrepareCamera>;
}
