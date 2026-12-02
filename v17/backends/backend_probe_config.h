#pragma once
#include "backend_abi.h"
#include "backend_catalog.h"
#include <QFileInfo>
#include <QString>
#include <QByteArray>
#include <QCryptographicHash>
#include <iostream>

namespace cse::backends::probe {
inline CseBackendFrame frame(const cse::v17render::BackendDescriptor& d,bool night){
    CseBackendFrame f{};f.struct_size=sizeof(f);f.width=640;f.height=360;f.samples=1;
    f.bounces=d.id==cse::v17render::Backend::CpuGi?2u:4u;
    f.eye[0]=29.9061f;f.eye[1]=2.245f;f.eye[2]=-18.3396f;
    f.target[0]=29.0431f;f.target[1]=2.2861f;f.target[2]=-18.8431f;
    f.fov=61;f.render_hour=night?22.f:14.75f;f.shadow_hour=f.render_hour;
    f.flags=d.gi?CSE_BACKEND_FRAME_GI:0;
    return f;
}
inline void report(const QByteArray& bytes,double ms){
    std::cout<<"pixels "<<bytes.size()/4<<" wall_ms "<<ms<<" sha256 "
             <<QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex().constData()<<"\n";
}
}
