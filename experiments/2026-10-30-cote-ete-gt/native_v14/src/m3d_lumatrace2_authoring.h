#pragma once
#include "m3d_v16_bridge.h"
#include <QJsonArray>
#include <QJsonObject>
#include <cmath>

namespace m3d::v16::lumatrace2_authoring {
inline bool parseSampleLevel(const QJsonValue& v,uint8_t& n){
            if(v.isUndefined()||v.isNull())return true;
            if(!v.isDouble())return false;
            const double q=v.toDouble();if(!std::isfinite(q)||q<0||q>4||std::floor(q)!=q)return false;
            n=uint8_t(q);return true;
}

inline bool applyInstance(const QJsonObject& j,const QJsonObject& manifest,
                          const ObjectInfo& object,Scene& render,QString& error){
        // Check signed ranges before any conversion to size_t or vector access.
        if(object.firstTriangle<0||object.triangleCount<0||size_t(object.firstTriangle)>render.obj.size()||
           size_t(object.triangleCount)!=render.obj.size()-size_t(object.firstTriangle)||
           render.lumaTraceSamples.size()>size_t(object.firstTriangle)){
            error="Invalid LumaTrace triangle range: "+object.id;return false;
        }
        // Explicit instance value overrides the optional manifest default.
        const auto authored=j.contains("lumaTraceSamples")?j.value("lumaTraceSamples"):manifest.value("lumaTraceDefaultSamples");
        uint8_t level=255;
        if(!parseSampleLevel(authored,level)){error="Invalid lumaTraceSamples: "+object.id;return false;}
        if(level!=255||j.contains("lumaTraceTriangleSamples")||!render.lumaTraceSamples.empty()){
            render.lumaTraceSamples.resize(size_t(object.firstTriangle),255);
            render.lumaTraceSamples.resize(render.obj.size(),level);
        }
        if(j.contains("lumaTraceTriangleSamples")){
            const auto values=j.value("lumaTraceTriangleSamples");
            if(!values.isArray()||values.toArray().size()!=object.triangleCount){error="Invalid lumaTraceTriangleSamples length: "+object.id;return false;}
            const auto array=values.toArray();
            for(int k=0;k<object.triangleCount;++k){uint8_t value=level;
                if(!parseSampleLevel(array[k],value)){error="Invalid triangle LumaTrace sample value: "+object.id;return false;}
                render.lumaTraceSamples[size_t(object.firstTriangle)+size_t(k)]=value;
            }
        }
    return true;
}
} // namespace m3d::v16::lumatrace2_authoring
