#include "v18_scene_adapter.h"
#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_zreflect_catalog.h"

#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_lumatrace_bvh4.h"

#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QMatrix4x4>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <climits>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace cse::warp::v18backends {
namespace {
using namespace m3d;
using namespace m3d::v16;

QMatrix4x4 matrixFromColumns(const float* values) {
    QMatrix4x4 m;
    for(int c=0;c<4;++c)for(int row=0;row<4;++row)m(row,c)=values[c*4+row];
    return m;
}
bool instanceTransform(const float* world,const float* referenceInverse,InstanceTransform& out) {
    const QMatrix4x4 relative=matrixFromColumns(world)*matrixFromColumns(referenceInverse);
    bool ok=false;
    const QMatrix4x4 inverse=relative.inverted(&ok);
    if(!ok||!relative.isAffine())return false;
    for(int r=0;r<3;++r)for(int c=0;c<4;++c){
        out.world[r][c]=relative(r,c);
        out.normal[r][c]=c<3?inverse(c,r):0.f;
    }
    return true;
}
bool finite(float v) { return std::isfinite(v); }

QString idFor(uint64_t value) {
    return QStringLiteral("v18_%1").arg(value, 16, 16, QLatin1Char('0'));
}

QJsonObject jsonObject(const char* data) {
    if (!data || !*data) return {};
    QJsonParseError parse;
    const auto doc = QJsonDocument::fromJson(QByteArray(data), &parse);
    return parse.error == QJsonParseError::NoError && doc.isObject()
        ? doc.object() : QJsonObject{};
}

uint32_t packRgb(QRgb p) {
    return (uint32_t(qRed(p)) << 16) | (uint32_t(qGreen(p)) << 8) | uint32_t(qBlue(p));
}

uint16_t pack565(float r, float g, float b) {
    const auto q = [](float x, unsigned max) {
        return unsigned(std::lround(std::clamp(x, 0.f, 1.f) * float(max)));
    };
    return uint16_t((q(r, 31) << 11) | (q(g, 63) << 5) | q(b, 31));
}

V decode565(uint16_t p) {
    return {float((p >> 11) & 31u) / 31.f,
            float((p >> 5) & 63u) / 63.f,
            float(p & 31u) / 31.f};
}

float srgbToLinear(float x) {
    return x <= .04045f ? x / 12.92f : std::pow((x + .055f) / 1.055f, 2.4f);
}

float linearToSrgb(float x) {
    x = std::max(0.f, x);
    return x <= .0031308f ? 12.92f * x : 1.055f * std::pow(x, 1.f / 2.4f) - .055f;
}

void buildColorMips(Material& material) {
    while (!material.colorMip.empty() && material.colorMip.back().size > 1) {
        const auto& src = material.colorMip.back();
        ColorLevel dst;
        dst.size = src.size / 2;
        dst.p.resize(size_t(dst.size) * dst.size);
        for (uint32_t y = 0; y < dst.size; ++y) {
            for (uint32_t x = 0; x < dst.size; ++x) {
                float rgb[3]{};
                for (uint32_t dy = 0; dy < 2; ++dy) {
                    for (uint32_t dx = 0; dx < 2; ++dx) {
                        const uint32_t p = src.p[size_t(y * 2 + dy) * src.size + x * 2 + dx];
                        rgb[0] += srgbToLinear(float((p >> 16) & 255u) / 255.f);
                        rgb[1] += srgbToLinear(float((p >> 8) & 255u) / 255.f);
                        rgb[2] += srgbToLinear(float(p & 255u) / 255.f);
                    }
                }
                const auto q = [](float x) { return uint32_t(std::lround(std::clamp(x, 0.f, 1.f) * 255.f)); };
                dst.p[size_t(y) * dst.size + x] =
                    (q(linearToSrgb(rgb[0] * .25f)) << 16) |
                    (q(linearToSrgb(rgb[1] * .25f)) << 8) | q(linearToSrgb(rgb[2] * .25f));
            }
        }
        material.colorMip.push_back(std::move(dst));
    }
}

void buildPackedMips(std::vector<Level>& chain, bool normal) {
    while (!chain.empty() && chain.back().size > 1) {
        const auto& src = chain.back();
        Level dst;
        dst.size = src.size / 2;
        dst.p.resize(size_t(dst.size) * dst.size);
        for (uint32_t y = 0; y < dst.size; ++y) {
            for (uint32_t x = 0; x < dst.size; ++x) {
                V value{};
                for (uint32_t dy = 0; dy < 2; ++dy)
                    for (uint32_t dx = 0; dx < 2; ++dx) {
                        V p = decode565(src.p[size_t(y * 2 + dy) * src.size + x * 2 + dx]);
                        value = value + (normal ? p * 2.f - V{1, 1, 1} : p);
                    }
                if (normal) value = norm(value);
                else value = value * .25f;
                if (normal) value = (value + V{1, 1, 1}) * .5f;
                dst.p[size_t(y) * dst.size + x] = pack565(value.x, value.y, value.z);
            }
        }
        chain.push_back(std::move(dst));
    }
}

QImage textureImage(const CseWarpSceneDescV1& scene, uint32_t index, std::string& error) {
    if (index == CSE_WARP_BACKEND_NO_INDEX) return {};
    if (index >= scene.texture_count || !scene.textures) {
        error = "material texture index is out of range";
        return {};
    }
    const auto& tex = scene.textures[index];
    if (!tex.encoded_bytes || !tex.byte_count || tex.byte_count > uint64_t(INT_MAX)) {
        error = "texture payload is empty or too large";
        return {};
    }
    QImage decoded = QImage::fromData(tex.encoded_bytes, int(tex.byte_count));
    if (decoded.isNull()) {
        error = std::string("cannot decode texture ") + (tex.resource_id ? tex.resource_id : "");
        return {};
    }
    const uint32_t edge = std::min<uint32_t>(2048, std::max<uint32_t>(16,
        std::max(uint32_t(decoded.width()), uint32_t(decoded.height()))));
    uint32_t power = 16;
    while (power < edge && power < 2048) power <<= 1;
    return decoded.convertToFormat(QImage::Format_RGB32)
        .scaled(int(power), int(power), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

bool fillMaterial(const CseWarpSceneDescV1& scene, uint32_t index, Material& out,
                  QJsonObject& authored, std::string& error) {
    const auto& src = scene.materials[index];
    out = Material{};
    authored = jsonObject(src.source_properties_json);
    out.name = authored.value(QStringLiteral("resourceId")).toString(
        QStringLiteral("v18:%1").arg(index)).toStdString();
    out.metallic = std::clamp(src.metallic, 0.f, 1.f);
    out.opticalMirror = (src.flags & CSE_WARP_MATERIAL_OPTICAL_MIRROR) != 0;
    const float roughness = std::clamp(src.roughness, .01f, 1.f);
    out.roughnessScale = std::clamp(float(authored.value(QStringLiteral("roughnessScale")).toDouble(out.opticalMirror ? double(roughness) : 1.0)), .01f, 2.f);
    out.transmissionPercent = uint8_t(std::lround(std::clamp(src.transmission, 0.f, 1.f) * 100.f));
    out.refractiveIndex = std::clamp(src.refractive_index, 1.f, 4.f);
    const float reflectivity = std::clamp(float(authored.value(QStringLiteral("reflectivity")).toDouble(.04f + out.metallic * .8f)), 0.f, 1.f);
    out.reflectivityPercent = uint8_t(std::lround(reflectivity * 100.f));
    out.reflectivityOverride = authored.contains(QStringLiteral("reflectivity"));
    const auto lightingValue=authored.value(QStringLiteral("rasterLighting"));
    if(!lightingValue.isUndefined()){
        if(!lightingValue.isObject()){error="Invalid rasterLighting: "+out.name;return false;}
        const auto lighting=lightingValue.toObject();
        const auto read=[&](const char* key,float& dest,float lo,float hi){
            const auto v=lighting.value(QLatin1String(key));
            if(v.isUndefined())return true;
            const double x=v.toDouble(-1);
            if(!v.isDouble() || !std::isfinite(x) || x<lo || x>hi)return false;
            dest=float(x);return true;
        };
        if(!read("ambient",out.rasterAmbient,0.f,4.f) ||
           !read("dayAmbient",out.rasterDayAmbient,0.f,4.f) ||
           !read("sun",out.rasterSun,0.f,4.f) ||
           !read("specular",out.rasterSpecular,0.f,4.f) ||
           !read("specularPower",out.rasterSpecularPower,1.f,256.f)){
            error="Invalid rasterLighting coefficient: "+out.name;return false;
        }
    }
    out.emissionColor = {src.emission_color[0], src.emission_color[1], src.emission_color[2]};
    out.emissionIntensity = std::max(0.f, src.emission_intensity);
    out.emissionAuthored = out.emissionIntensity > 0.f;
    out.surfaceAuthored = true;

    authored.insert(QStringLiteral("id"), QString::fromStdString(out.name));
    authored.insert(QStringLiteral("roughness"), double(roughness));
    authored.insert(QStringLiteral("metallic"), double(out.metallic));
    authored.insert(QStringLiteral("transmission"), double(src.transmission));
    authored.insert(QStringLiteral("opticalMirror"), (src.flags & CSE_WARP_MATERIAL_OPTICAL_MIRROR) != 0);
    if ((src.flags & CSE_WARP_MATERIAL_OPTICAL_MIRROR) &&
        !authored.contains(QStringLiteral("planarReflection")))
        authored.insert(QStringLiteral("planarReflection"),QStringLiteral("enabled"));
    out.waterSurface = authored.value(QStringLiteral("waterSurface")).toBool() ||
        authored.value(QStringLiteral("surfaceModel")).toString()==QStringLiteral("water") || out.name == "cse_pool_water";
    const auto thin=authored.value(QStringLiteral("thinWalled"));
    if(!thin.isUndefined()){
        if(!thin.isBool()){error="Invalid thinWalled: "+out.name;return false;}
        out.thinWalled=thin.toBool();
    }else if(out.waterSurface)out.thinWalled=false;
    const auto thickness=authored.value(QStringLiteral("thickness"));
    if(!thickness.isUndefined()){
        const double value=thickness.toDouble(-1);
        if(!thickness.isDouble() || !std::isfinite(value) || value<0 || value>100){
            error="Invalid thickness: "+out.name;return false;
        }
        out.opticalThickness=float(value);
    }
    const auto absorption=authored.value(QStringLiteral("absorption"));
    if(!absorption.isUndefined()){
        const auto values=absorption.toArray();
        if(!absorption.isArray() || values.size()!=3){
            error="Invalid absorption: "+out.name;return false;
        }
        float channels[3];
        for(int i=0;i<3;++i){
            const double value=values[i].toDouble(-1);
            if(!values[i].isDouble() || !std::isfinite(value) || value<0 || value>1000){
                error="Invalid absorption: "+out.name;return false;
            }
            channels[i]=float(value);
        }
        out.absorptionCoefficient={channels[0],channels[1],channels[2]};
    }

    const auto detailValue=authored.value(QStringLiteral("textureDetail"));
    if(!detailValue.isUndefined() && !detailValue.isObject()){
        error="Invalid textureDetail: "+out.name;return false;
    }
    const auto detail=detailValue.toObject();
    const auto mode=detail.value(QStringLiteral("mode")).toString(QStringLiteral("auto"));
    if(mode!=QStringLiteral("auto") && mode!=QStringLiteral("preserve")){
        error="Invalid textureDetail.mode: "+out.name;return false;
    }
    const auto minimum=detail.value(QStringLiteral("minResolution"));
    if(!minimum.isUndefined() && (!minimum.isDouble() || minimum.toDouble()!=minimum.toInt() ||
       minimum.toInt()<64 || minimum.toInt()>2048 || (minimum.toInt()&(minimum.toInt()-1)))){
        error="Invalid textureDetail.minResolution: "+out.name;return false;
    }
    const bool artwork=out.name=="cse_energetik_fresco" || out.name=="cse_personnage_facade" ||
                       out.name=="v653_zorb_mural";
    const bool preserve=detailValue.isUndefined()?artwork:mode==QStringLiteral("preserve");
    const QImage albedo = textureImage(scene, src.base_color_texture, error);
    if (!error.empty()) return false;
    if (!albedo.isNull()) {
        ColorLevel level;
        level.size = uint32_t(albedo.width());
        level.p.resize(size_t(level.size) * level.size);
        for (uint32_t y = 0; y < level.size; ++y) {
            const auto* row = reinterpret_cast<const QRgb*>(albedo.constScanLine(int(y)));
            for (uint32_t x = 0; x < level.size; ++x)
                level.p[size_t(y) * level.size + x] = packRgb(row[x]);
        }
        if(preserve && level.size>=64){
            const int floor=minimum.isUndefined()?int(level.size):minimum.toInt();
            if(floor>int(level.size)){error="Protected artwork exceeds source resolution: "+out.name;return false;}
            out.preserveTextureDetail=true;
            out.minimumTextureResolution=uint32_t(floor);
        }else if(preserve && !detailValue.isUndefined()){
            error="Protected artwork source is too small: "+out.name;return false;
        }
        out.colorMip.push_back(std::move(level));
        out.imageAlbedo = true;
    } else {
        ColorLevel level;
        level.size = 1;
        const auto channel = [](float v) { return uint32_t(std::lround(std::clamp(v, 0.f, 1.f) * 255.f)); };
        level.p.push_back((channel(src.base_color[0]) << 16) |
                          (channel(src.base_color[1]) << 8) | channel(src.base_color[2]));
        out.colorMip.push_back(std::move(level));
    }
    out.imageAlbedoRoughness = roughness;
    buildColorMips(out);

    const QImage normal = textureImage(scene, src.normal_texture, error);
    if (!error.empty()) return false;
    if (!normal.isNull()) {
        Level level;
        level.size = uint32_t(normal.width());
        level.p.resize(size_t(level.size) * level.size);
        for (uint32_t y = 0; y < level.size; ++y) {
            const auto* row = reinterpret_cast<const QRgb*>(normal.constScanLine(int(y)));
            for (uint32_t x = 0; x < level.size; ++x) {
                const QRgb p = row[x];
                level.p[size_t(y) * level.size + x] = pack565(qRed(p) / 255.f, qGreen(p) / 255.f, qBlue(p) / 255.f);
            }
        }
        out.normalMip.push_back(std::move(level));
        buildPackedMips(out.normalMip, true);
    }

    const QImage mr = textureImage(scene, src.metallic_roughness_texture, error);
    if (!error.empty()) return false;
    if (!mr.isNull()) {
        Level level;
        level.size = uint32_t(mr.width());
        level.p.resize(size_t(level.size) * level.size);
        double metalSum = 0.0;
        for (uint32_t y = 0; y < level.size; ++y) {
            const auto* row = reinterpret_cast<const QRgb*>(mr.constScanLine(int(y)));
            for (uint32_t x = 0; x < level.size; ++x) {
                const QRgb p = row[x];
                const float rough = roughness * qGreen(p) / 255.f;
                const float metal = qBlue(p) / 255.f;
                metalSum += metal;
                level.p[size_t(y) * level.size + x] = pack565(rough, rough, rough);
            }
        }
        const auto texelCount = uint64_t(level.size) * level.size;
        out.roughnessMip.push_back(std::move(level));
        buildPackedMips(out.roughnessMip, false);
        out.metallic *= texelCount ? float(metalSum / double(texelCount)) : 1.f;
    } else {
        Level level;
        level.size = 1;
        level.p.push_back(pack565(roughness, roughness, roughness));
        out.roughnessMip.push_back(std::move(level));
    }

    return true;
}

V transformPoint(const float* m, V p) {
    return {m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12],
            m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13],
            m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]};
}

// Recognize a closed, face-split unit box from the existing V18 mesh.
// The importer stores normalized face UVs. V17 tiled ordinary box materials
// in world units, while authored triangle meshes keep their original UVs.
bool isFaceSplitBox(const CseWarpMeshV1& mesh) {
    if (mesh.vertex_count!=24 || mesh.index_count!=36 || !mesh.vertices) return false;
    float lo[3]={INFINITY,INFINITY,INFINITY}, hi[3]={-INFINITY,-INFINITY,-INFINITY};
    for (uint32_t i=0;i<24;++i) for (int k=0;k<3;++k) {
        const float v=mesh.vertices[i].position[k];
        if (!std::isfinite(v)) return false;
        lo[k]=std::min(lo[k],v); hi[k]=std::max(hi[k],v);
    }
    for (int k=0;k<3;++k) if (hi[k]-lo[k]<1.e-6f) return false;
    unsigned faces=0;
    for (uint32_t i=0;i<24;++i) {
        const auto& v=mesh.vertices[i];
        int axis=-1;
        for (int k=0;k<3;++k) {
            if (std::abs(v.position[k]-lo[k])>1.e-5f && std::abs(v.position[k]-hi[k])>1.e-5f) return false;
            if (std::abs(v.normal[k])>.999f) axis=k;
        }
        if (axis<0) return false;
        faces |= 1u << (axis*2+(v.normal[axis]>0 ? 1 : 0));
    }
    return faces==63;
}

bool axisAligned(const float* m) {
    return std::abs(m[1])+std::abs(m[2])+std::abs(m[4])+std::abs(m[6])+std::abs(m[8])+std::abs(m[9])<1.e-6f;
}

// Inverse transpose is constant for an instance. Compute it once, then
// transform each indexed vertex only on its first use.
struct NormalTransform {
    double m[9]{};
    bool initialize(const float* t) {
        const double a=t[0], b=t[4], c=t[8], d=t[1], e=t[5], f=t[9],
                     g=t[2], h=t[6], i=t[10];
        const double det=a*(e*i-f*h)-b*(d*i-f*g)+c*(d*h-e*g);
        if(!std::isfinite(det) || std::abs(det)<1.e-14)return false;
        const double inv=1.0/det;
        const double cof[]={e*i-f*h,f*g-d*i,d*h-e*g,
                            c*h-b*i,a*i-c*g,b*g-a*h,
                            b*f-c*e,c*d-a*f,a*e-b*d};
        for(int k=0;k<9;++k)m[k]=cof[k]*inv;
        return true;
    }
    bool apply(V n,V& result) const {
        result=norm({float(m[0]*n.x+m[1]*n.y+m[2]*n.z),
                     float(m[3]*n.x+m[4]*n.y+m[5]*n.z),
                     float(m[6]*n.x+m[7]*n.y+m[8]*n.z)});
        return finite(result.x)&&finite(result.y)&&finite(result.z);
    }
};

// Translation preserves normals. Recompute the position-dependent triangle
// cache from the rounded world coordinates, so ray intersections stay valid.
bool translateTriangle(Obj& result,const Obj& source,V delta) {
    Obj o=source;
    o.a=source.a+delta;o.b=source.b+delta;o.c=source.c+delta;
    const auto finiteV=[](V v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);};
    if(!finiteV(o.a)||!finiteV(o.b)||!finiteV(o.c) ||
       !finiteV(o.n0)||!finiteV(o.n1)||!finiteV(o.n2) ||
       dot(o.n0,o.n0)<1.e-12f||dot(o.n1,o.n1)<1.e-12f||dot(o.n2,o.n2)<1.e-12f)
        return false;
    const V e1=o.b-o.a,e2=o.c-o.a,face=cross(e1,e2);
    const float area2=dot(face,face);
    if(!std::isfinite(area2)||area2<1.e-30f)return false;
    o.mn={std::min({o.a.x,o.b.x,o.c.x}),std::min({o.a.y,o.b.y,o.c.y}),std::min({o.a.z,o.b.z,o.c.z})};
    o.mx={std::max({o.a.x,o.b.x,o.c.x}),std::max({o.a.y,o.b.y,o.c.y}),std::max({o.a.z,o.b.z,o.c.z})};
    o.center=e1;o.core=e2;
    o.uv0.z=dot(e1,e1);o.uv1.z=dot(e1,e2);o.uv2.z=dot(e2,e2);
    const float det=o.uv0.z*o.uv2.z-o.uv1.z*o.uv1.z;
    if(!std::isfinite(det))return false;
    o.len2=std::abs(det)>1.e-20f?1.f/det:0.f;
    result=o;return true;
}

bool makeTriangle(Obj& result, V a, V b, V c, V na, V nb, V nc,
                    V uva, V uvb, V uvc, uint8_t material) {
    if(!finite(a.x)||!finite(a.y)||!finite(a.z)||!finite(b.x)||!finite(b.y)||!finite(b.z)||
       !finite(c.x)||!finite(c.y)||!finite(c.z))return false;
    const V edge1 = b - a, edge2 = c - a;
    const V face = norm(cross(edge1, edge2));
    if (!finite(face.x) || !finite(face.y) || !finite(face.z) || length(face) < 1.e-8f) return false;
    Obj o;
    o.kind = Kind::Triangle;
    o.mat = material;
    o.a = a; o.b = b; o.c = c;
    o.n0 = length(na) > 1.e-8f ? norm(na) : face;
    o.n1 = length(nb) > 1.e-8f ? norm(nb) : face;
    o.n2 = length(nc) > 1.e-8f ? norm(nc) : face;
    o.uv0 = uva; o.uv1 = uvb; o.uv2 = uvc;
    o.mn = {std::min({a.x, b.x, c.x}), std::min({a.y, b.y, c.y}), std::min({a.z, b.z, c.z})};
    o.mx = {std::max({a.x, b.x, c.x}), std::max({a.y, b.y, c.y}), std::max({a.z, b.z, c.z})};
    o.center = edge1;
    o.core = edge2;
    o.uv0.z = dot(edge1, edge1);
    o.uv1.z = dot(edge1, edge2);
    o.uv2.z = dot(edge2, edge2);
    const float det = o.uv0.z * o.uv2.z - o.uv1.z * o.uv1.z;
    o.len2 = std::abs(det) > 1.e-20f ? 1.f / det : 0.f;
    result=o;
    return true;
}

void appendTriangle(Scene& scene, V a, V b, V c, V na, V nb, V nc,
                    V uva, V uvb, V uvc, uint8_t material) {
    Obj o;
    if(makeTriangle(o,a,b,c,na,nb,nc,uva,uvb,uvc,material))scene.obj.push_back(o);
}

V centroid(const Obj& o) { return (o.mn + o.mx) * .5f; }

// Build the upper hierarchy over authored objects, then subdivide triangles
// within each object. Both the CPU and the existing GPU BVH4 traversal use
// these nodes, including for off-camera shadow and reflection rays.
void buildObjectBvh(Scene& scene) {
    scene.order.clear();scene.node.clear();
    if(scene.sourceObjects.empty())return;
    std::vector<std::size_t> objects(scene.sourceObjects.size());
    std::iota(objects.begin(),objects.end(),std::size_t(0));
    const auto extend=[](V& lo,V& hi,V a,V b) {
        lo={std::min(lo.x,a.x),std::min(lo.y,a.y),std::min(lo.z,a.z)};
        hi={std::max(hi.x,b.x),std::max(hi.y,b.y),std::max(hi.z,b.z)};
    };
    const auto axisFor=[](V span) {return span.x>=span.y&&span.x>=span.z?0:span.y>=span.z?1:2;};
    const auto component=[](V v,int axis) {return axis==0?v.x:axis==1?v.y:v.z;};
    const auto triangles=[&](auto&& self,int begin,int end)->int {
        const int node=int(scene.node.size());scene.node.push_back(Node{});
        V lo{INF,INF,INF},hi{-INF,-INF,-INF};
        for(int i=begin;i<end;++i) {
            const auto& t=scene.obj[scene.order[size_t(i)]];
            extend(lo,hi,t.mn,t.mx);
        }
        scene.node[size_t(node)].mn=lo;scene.node[size_t(node)].mx=hi;
        if(end-begin<=8) {
            scene.node[size_t(node)].start=begin;scene.node[size_t(node)].count=end-begin;
            return node;
        }
        const int axis=axisFor(hi-lo),mid=begin+(end-begin)/2;
        std::nth_element(scene.order.begin()+begin,scene.order.begin()+mid,scene.order.begin()+end,
            [&](uint32_t a,uint32_t b) {
                const float ca=component(centroid(scene.obj[a]),axis),cb=component(centroid(scene.obj[b]),axis);
                return ca==cb?a<b:ca<cb;
            });
        const int left=self(self,begin,mid),right=self(self,mid,end);
        scene.node[size_t(node)].left=left;scene.node[size_t(node)].right=right;
        return node;
    };
    const auto top=[&](auto&& self,size_t begin,size_t end)->int {
        if(end-begin==1) {
            const auto& object=scene.sourceObjects[objects[begin]];
            const int first=int(scene.order.size());
            for(uint32_t j=0;j<object.triangleCount;++j)scene.order.push_back(object.firstTriangle+j);
            return triangles(triangles,first,int(scene.order.size()));
        }
        const int node=int(scene.node.size());scene.node.push_back(Node{});
        V lo{INF,INF,INF},hi{-INF,-INF,-INF};
        for(size_t i=begin;i<end;++i) {
            const auto& o=scene.sourceObjects[objects[i]];extend(lo,hi,o.mn,o.mx);
        }
        scene.node[size_t(node)].mn=lo;scene.node[size_t(node)].mx=hi;
        const int axis=axisFor(hi-lo);const size_t mid=begin+(end-begin)/2;
        std::nth_element(objects.begin()+begin,objects.begin()+mid,objects.begin()+end,
            [&](size_t a,size_t b) {
                const auto& x=scene.sourceObjects[a];const auto& y=scene.sourceObjects[b];
                const float ca=component(x.mn+x.mx,axis),cb=component(y.mn+y.mx,axis);
                return ca==cb?a<b:ca<cb;
            });
        const int left=self(self,begin,mid),right=self(self,mid,end);
        scene.node[size_t(node)].left=left;scene.node[size_t(node)].right=right;
        return node;
    };
    scene.order.reserve(scene.obj.size());
    scene.root=top(top,0,objects.size());
}

void updateObjectVisibilityBounds(Scene& scene) {
    struct Extent { V mn{INF,INF,INF},mx{-INF,-INF,-INF}; };
    std::unordered_map<uint64_t,Extent> bounds;
    bounds.reserve(scene.sourceObjects.size());
    for(const auto& item:scene.sourceObjects) {
        auto& b=bounds[item.id];
        b.mn={std::min(b.mn.x,item.mn.x),std::min(b.mn.y,item.mn.y),std::min(b.mn.z,item.mn.z)};
        b.mx={std::max(b.mx.x,item.mx.x),std::max(b.mx.y,item.mx.y),std::max(b.mx.z,item.mx.z)};
    }
    for(auto& item:scene.sourceObjects) {
        const auto& b=bounds.at(item.id);
        item.visibilityMin=b.mn;item.visibilityMax=b.mx;
    }
}

bool rigidTransform(const QMatrix4x4& matrix) {
    // Translation and rotation preserve planar eligibility. Scaling or shear
    // can change it, so those transforms require a catalogue refresh.
    for(int a=0;a<3;++a)for(int b=a;b<3;++b){
        float dot=0.f;
        for(int r=0;r<3;++r)dot+=matrix(r,a)*matrix(r,b);
        if(std::abs(dot-(a==b?1.f:0.f))>1.e-4f)return false;
    }
    return true;
}

void addDatabaseResource(SceneDatabase& db, const QString& kind, const QJsonArray& values) {
    Resource resource;
    resource.path = QStringLiteral("v18/%1.json").arg(kind);
    resource.data.insert(kind, values);
    Sector sector;
    sector.id = QStringLiteral("v18");
    sector.resources[kind].push_back(std::move(resource));
    db.sectors.push_back(std::move(sector));
}
} // namespace

bool adaptScene(const CseWarpSceneDescV1& source, AdaptedScene& output,
                std::string& error) {
    output = {};
    error.clear();
    if (source.struct_size < sizeof(CseWarpSceneDescV1) ||
        !source.mesh_count || !source.material_count || !source.draw_item_count ||
        !source.meshes || !source.materials || !source.draw_items) {
        error = "V18 scene snapshot is incomplete";
        return false;
    }
    if (source.material_count > 256u) {
        error = "V17 material table supports at most 256 material slots";
        return false;
    }

    auto runtime = std::make_shared<Runtime>();
    auto database = std::make_shared<SceneDatabase>();
    runtime->title = QStringLiteral("WARP V18 object snapshot");
    database->name = runtime->title;
    database->revision = QString::number(source.resource_revision);
    // Every V18 object scene is authored explicitly. Never add the legacy
    // infinite-looking raster ground over its geometry.
    runtime->renderScene.finiteGround = true;
    runtime->renderScene.gpuCacheIdentity = source.resource_revision ? source.resource_revision : 1;
    runtime->renderScene.gpuCacheRevision = source.transform_revision ? source.transform_revision : 1;
    runtime->renderScene.gpuGeometryRevision = runtime->renderScene.gpuCacheRevision;
    runtime->renderScene.gpuMaterialRevision = runtime->renderScene.gpuCacheRevision;
    runtime->renderScene.gpuParametersRevision = runtime->renderScene.gpuCacheRevision;

    QJsonArray materialEntries;
    runtime->renderScene.mat.reserve(source.material_count);
    for (uint32_t i = 0; i < source.material_count; ++i) {
        QJsonObject authored;
        Material material;
        if (!fillMaterial(source, i, material, authored, error)) return false;
        const QString materialId = QString::fromStdString(material.name);
        authored.insert(QStringLiteral("id"), materialId);
        materialEntries.append(authored);
        runtime->materialIndex.insert(materialId, int(i));
        runtime->renderScene.mat.push_back(std::move(material));
    }

    QJsonArray instanceEntries;
    std::unordered_map<uint64_t, AdaptedScene::ItemRange> ranges;
    runtime->objects.reserve(int(source.draw_item_count));
    std::vector<signed char> boxByMesh(source.mesh_count,-1);
    struct WorldVertex { V position{},normal{}; bool ready=false; };
    std::vector<WorldVertex> worldVertices;
    for (uint32_t itemIndex = 0; itemIndex < source.draw_item_count; ++itemIndex) {
        const auto& item = source.draw_items[itemIndex];
        if (item.mesh_index >= source.mesh_count || item.material_index >= source.material_count) {
            error = "V18 draw item references a missing mesh or material";
            return false;
        }
        const auto& mesh = source.meshes[item.mesh_index];
        if (!mesh.vertices || !mesh.indices || mesh.index_count < 3 || mesh.index_count % 3 != 0) {
            error = "V18 mesh is empty or does not contain triangle indices";
            return false;
        }
        if (mesh.vertex_count > uint32_t(INT_MAX) || mesh.index_count > uint32_t(INT_MAX) ||
            runtime->renderScene.obj.size() > size_t(INT_MAX)) {
            error = "V18 mesh exceeds the renderer index range";
            return false;
        }
        const int first = int(runtime->renderScene.obj.size());
        const auto materialId = QString::fromStdString(runtime->renderScene.mat[item.material_index].name);
        auto& boxFlag=boxByMesh[item.mesh_index];
        if(boxFlag<0)boxFlag=isFaceSplitBox(mesh)?1:0;
        const bool box=boxFlag!=0;
        NormalTransform normalTransform;
        if(!normalTransform.initialize(item.world_from_local)) {
            error="V18 draw-item transform is singular"; return false;
        }
        worldVertices.clear();
        worldVertices.resize(mesh.vertex_count);
        auto prepareVertex=[&](uint32_t index)->bool {
            auto& out=worldVertices[index];
            if(out.ready)return true;
            const auto& v=mesh.vertices[index];
            out.position=transformPoint(item.world_from_local,{v.position[0],v.position[1],v.position[2]});
            if(!normalTransform.apply({v.normal[0],v.normal[1],v.normal[2]},out.normal))return false;
            out.ready=true;
            return true;
        };
        const bool uniqueArt=materialId==QStringLiteral("cse_energetik_fresco") ||
                             materialId==QStringLiteral("cse_personnage_facade");
        for (uint32_t index = 0; index < mesh.index_count; index += 3) {
            const uint32_t ia = mesh.indices[index], ib = mesh.indices[index + 1], ic = mesh.indices[index + 2];
            if (ia >= mesh.vertex_count || ib >= mesh.vertex_count || ic >= mesh.vertex_count) {
                error = "V18 mesh index is out of range";
                return false;
            }
            const auto& va = mesh.vertices[ia];
            const auto& vb = mesh.vertices[ib];
            const auto& vc = mesh.vertices[ic];
            if(!prepareVertex(ia)||!prepareVertex(ib)||!prepareVertex(ic)) {
                error="V18 vertex normal transform failed"; return false;
            }
            const V a=worldVertices[ia].position,b=worldVertices[ib].position,c=worldVertices[ic].position;
            const V na=worldVertices[ia].normal,nb=worldVertices[ib].normal,nc=worldVertices[ic].normal;
            float us=1.f,vs=1.f;
            if (box && !uniqueArt) {
                // World distance per unit UV, matching the retained box
                // generator's one texture repeat per two metres.
                const float du1=vb.uv[0]-va.uv[0],dv1=vb.uv[1]-va.uv[1];
                const float du2=vc.uv[0]-va.uv[0],dv2=vc.uv[1]-va.uv[1];
                const float det=du1*dv2-du2*dv1;
                if (std::abs(det)>1.e-6f) {
                    us=length(((b-a)*dv2-(c-a)*dv1)/det)*.5f;
                    vs=length(((c-a)*du1-(b-a)*du2)/det)*.5f;
                }
            }
            appendTriangle(runtime->renderScene, a, b, c, na, nb, nc,
                {va.uv[0]*us, va.uv[1]*vs, 0}, {vb.uv[0]*us, vb.uv[1]*vs, 0}, {vc.uv[0]*us, vc.uv[1]*vs, 0},
                uint8_t(item.material_index));
        }
        const int count = int(runtime->renderScene.obj.size()) - first;
        if (!count) continue;
        SourceObject sourceObject;
        sourceObject.id=item.object_id;
        sourceObject.firstTriangle=uint32_t(first);
        sourceObject.triangleCount=uint32_t(count);
        sourceObject.mn={INF,INF,INF}; sourceObject.mx={-INF,-INF,-INF};
        for(int j=0;j<count;++j) {
            const auto& tri=runtime->renderScene.obj[size_t(first+j)];
            sourceObject.mn={std::min(sourceObject.mn.x,tri.mn.x),std::min(sourceObject.mn.y,tri.mn.y),std::min(sourceObject.mn.z,tri.mn.z)};
            sourceObject.mx={std::max(sourceObject.mx.x,tri.mx.x),std::max(sourceObject.mx.y,tri.mx.y),std::max(sourceObject.mx.z,tri.mx.z)};
        }
        runtime->renderScene.sourceObjects.push_back(sourceObject);
        if (box && count==12 && axisAligned(item.world_from_local) &&
            runtime->renderScene.mat[item.material_index].transmissionPercent==0) {
            SourceBox sourceBox{};
            sourceBox.firstTriangle=uint32_t(first); sourceBox.triangleCount=12;
            sourceBox.material=item.material_index;
            sourceBox.mn={INF,INF,INF}; sourceBox.mx={-INF,-INF,-INF};
            for (uint32_t n=0;n<mesh.vertex_count;++n) {
                const auto& p=mesh.vertices[n].position;
                const V w=transformPoint(item.world_from_local,{p[0],p[1],p[2]});
                sourceBox.mn={std::min(sourceBox.mn.x,w.x),std::min(sourceBox.mn.y,w.y),std::min(sourceBox.mn.z,w.z)};
                sourceBox.mx={std::max(sourceBox.mx.x,w.x),std::max(sourceBox.mx.y,w.y),std::max(sourceBox.mx.z,w.z)};
            }
            runtime->renderScene.sourceBoxes.push_back(sourceBox);
        }
        AdaptedScene::ItemRange range;
        range.first = first; range.count = count;
        range.sourceObject=runtime->renderScene.sourceObjects.size()-1;
        std::copy_n(item.world_from_local, 16, range.world.begin());
        if (!ranges.emplace(item.item_id, range).second) {
            error = "duplicate V18 draw item id"; return false;
        }
        const QString itemId = idFor(item.item_id);
        ObjectInfo info;
        info.id = itemId;
        info.parent = idFor(item.object_id);
        info.material = materialId;
        info.firstTriangle = first;
        info.triangleCount = count;
        runtime->objects.push_back(info);

        QJsonObject properties = jsonObject(item.properties_json);
        properties.insert(QStringLiteral("id"), itemId);
        properties.insert(QStringLiteral("material"), materialId);
        properties.insert(QStringLiteral("objectId"), idFor(item.object_id));
        if (item.semantic_count && item.semantic_ids) {
            QJsonArray semantics;
            for (uint32_t s = 0; s < item.semantic_count; ++s)
                if (item.semantic_ids[s]) semantics.append(QString::fromUtf8(item.semantic_ids[s]));
            properties.insert(QStringLiteral("semantic"), semantics);
        }
        instanceEntries.append(properties);
    }
    if (runtime->renderScene.obj.empty()) {
        error = "V18 scene contains no valid triangles";
        return false;
    }

    // Only repeated, opaque, ordinary mesh resources qualify. Special surfaces,
    // boxes and optical/semantic draws keep their established rendering paths.
    {
        using Key=std::pair<uint32_t,uint32_t>;
        std::map<Key,std::vector<uint32_t>> groups;
        for(uint32_t i=0;i<source.draw_item_count;++i){
            const auto& item=source.draw_items[i];
            const auto& mat=runtime->renderScene.mat[item.material_index];
            if(item.semantic_flags || mat.transmissionPercent ||
               mat.waterSurface || boxByMesh[item.mesh_index]!=0 ||
               !ranges.count(item.item_id))continue;
            groups[{item.mesh_index,item.material_index}].push_back(i);
        }
        for(const auto& group:groups){
            if(group.second.size()<2){
                ranges.at(source.draw_items[group.second.front()].item_id).allowDynamicInstance=true;
                continue;
            }
            const auto& first=source.draw_items[group.second.front()];
            bool ok=false;
            const QMatrix4x4 inverse=matrixFromColumns(first.world_from_local).inverted(&ok);
            if(!ok)continue;
            SourceMeshBatch batch;
            for(int c=0;c<4;++c)for(int row=0;row<4;++row)
                batch.referenceInverse[c*4+row]=inverse(row,c);
            const auto& firstRange=ranges.at(first.item_id);
            const auto& triangles=runtime->renderScene.obj;
            batch.prototype.assign(triangles.begin()+firstRange.first,
                                   triangles.begin()+firstRange.first+firstRange.count);
            bool valid=true;
            for(const auto i:group.second){
                const auto& item=source.draw_items[i];const auto& range=ranges.at(item.item_id);
                const auto& bounds=runtime->renderScene.sourceObjects[range.sourceObject];
                SourceMeshInstance instance;
                instance.firstTriangle=uint32_t(range.first);instance.triangleCount=uint32_t(range.count);
                instance.mn=bounds.mn;instance.mx=bounds.mx;
                if(!instanceTransform(item.world_from_local,batch.referenceInverse,instance.transform)){
                    valid=false;break;
                }
                batch.instances.push_back(instance);
            }
            if(!valid)continue;
            const auto batchIndex=runtime->renderScene.sourceMeshBatches.size();
            for(size_t n=0;n<group.second.size();++n){
                auto& range=ranges.at(source.draw_items[group.second[n]].item_id);
                range.meshBatch=batchIndex;range.meshInstance=n;
            }
            runtime->renderScene.sourceMeshBatches.push_back(std::move(batch));
        }
    }

    updateObjectVisibilityBounds(runtime->renderScene);
    buildObjectBvh(runtime->renderScene);
    std::wstring bvhError;
    if (!buildLumaTraceBvh4(runtime->renderScene, runtime->lumaTraceBvh4, bvhError)) {
        error = "V18 scene BVH preparation failed: " + std::string(bvhError.begin(), bvhError.end());
        return false;
    }

    if (!output.refit.initialize(runtime->renderScene,runtime->lumaTraceBvh4)) {
        error = "V18 hierarchy cannot be refitted safely";
        return false;
    }

    addDatabaseResource(*database, QStringLiteral("instances"), instanceEntries);
    addDatabaseResource(*database, QStringLiteral("materials"), materialEntries);
    database->manifest = QJsonObject{{QStringLiteral("schema"), QStringLiteral("warp.v18.adapter/1")}};
    // The retained optical renderer requires its authored plane catalogue.
    auto opticalCatalogue=std::make_shared<m3d::zreflect::RuntimeCatalogue>();
    opticalCatalogue->initialize(*runtime,*database,database->manifest);
    if(!opticalCatalogue->update(*runtime,{},runtime->renderScene.opticalPlanes)) {
        error="V18 optical catalogue initialization failed";return false;
    }
    for(auto& entry:ranges)
        entry.second.opticalCandidate=opticalCatalogue->candidate(entry.second.sourceObject);
    for(size_t i=0;i<runtime->renderScene.sourceObjects.size();++i)
        output.visibilityGroups[runtime->renderScene.sourceObjects[i].id].push_back(i);

    for(size_t i=0;i<runtime->renderScene.sourceBoxes.size();++i)
        output.boxByFirstTriangle.emplace(runtime->renderScene.sourceBoxes[i].firstTriangle,i);
    output.runtime = std::move(runtime);
    output.database = std::move(database);
    output.opticalCatalogue=std::move(opticalCatalogue);
    output.items = std::move(ranges);
    return true;
}

bool updateTransforms(AdaptedScene& adapted, const CseWarpSceneDeltaV1& delta, std::string& error) {
    error.clear();
    adapted.transformTimings={};
    const auto timingStart=std::chrono::steady_clock::now();
    const auto milliseconds=[](auto start) {
        return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    };
    if (!adapted.runtime || (delta.transform_count && !delta.transforms)) return false;
    auto& scene = adapted.runtime->renderScene;
    struct Change { AdaptedScene::ItemRange* range; std::array<float, 16> world; QMatrix4x4 relative; };
    std::vector<Change> changes;
    changes.reserve(delta.transform_count);
    std::unordered_set<uint64_t> seen;
    seen.reserve(delta.transform_count);
    for (uint32_t i = 0; i < delta.transform_count; ++i) {
        const auto& update = delta.transforms[i];
        if(!seen.insert(update.item_id).second){error="duplicate V18 draw item update";return false;}
        for(float value:update.world_from_local)
            if(!std::isfinite(value)){error="non-finite V18 transform";return false;}
        auto found = adapted.items.find(update.item_id);
        if (found == adapted.items.end()) { error = "unknown V18 draw item"; return false; }
        // Physics may resend an unchanged pose. Avoid refits and GPU updates.
        if(std::equal(update.world_from_local,update.world_from_local+16,found->second.world.begin()))continue;
        QMatrix4x4 oldMatrix, next;
        for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r) {
            oldMatrix(r,c) = found->second.world[size_t(c)*4+r];
            next(r,c) = update.world_from_local[c*4+r];
        }
        bool invertible = false;
        const QMatrix4x4 inverse = oldMatrix.inverted(&invertible);
        bool nextInvertible=false;
        next.inverted(&nextInvertible);
        if (!invertible || !nextInvertible || !next.isAffine()) { error = "invalid V18 transform"; return false; }
        Change change{&found->second, {}, next * inverse};
        float relative[16];
        for(int c=0;c<4;++c)for(int r=0;r<4;++r)relative[c*4+r]=change.relative(r,c);
        NormalTransform normal;
        if(!normal.initialize(relative)){error="singular V18 transform";return false;}
        std::copy_n(update.world_from_local, 16, change.world.begin());
        changes.push_back(std::move(change));
    }
    // Direct lookup avoids scanning every static box on each physics tick.
    // Rotated or sheared boxes must use their exact triangles instead.
    auto& boxes=scene.sourceBoxes;
    std::vector<size_t> removeBoxes;
    for(const auto& change:changes) {
        const auto it=adapted.boxByFirstTriangle.find(uint32_t(change.range->first));
        if(it!=adapted.boxByFirstTriangle.end() && !axisAligned(change.world.data()))
            removeBoxes.push_back(it->second);
    }
    if(!removeBoxes.empty()) {
        std::sort(removeBoxes.begin(),removeBoxes.end(),std::greater<size_t>());
        for(const auto index:removeBoxes)boxes.erase(boxes.begin()+index);
        adapted.boxByFirstTriangle.clear();
        for(size_t i=0;i<boxes.size();++i)adapted.boxByFirstTriangle.emplace(boxes[i].firstTriangle,i);
    }
    for (auto& change : changes) {
        auto& range=*change.range;
        // Optical geometry keeps its original submission path.
        if(range.allowDynamicInstance && !range.opticalCandidate &&
           range.meshBatch==size_t(-1) && range.count>0) {
            bool invertible=false;
            const QMatrix4x4 inverse=matrixFromColumns(range.world.data()).inverted(&invertible);
            if(invertible) {
                SourceMeshBatch batch;
                for(int c=0;c<4;++c)for(int r=0;r<4;++r)
                    batch.referenceInverse[c*4+r]=inverse(r,c);
                batch.prototype.assign(scene.obj.begin()+range.first,
                                       scene.obj.begin()+range.first+range.count);
                const auto& bounds=scene.sourceObjects[range.sourceObject];
                SourceMeshInstance instance;
                instance.firstTriangle=uint32_t(range.first);
                instance.triangleCount=uint32_t(range.count);
                instance.mn=bounds.mn;instance.mx=bounds.mx;
                if(instanceTransform(range.world.data(),batch.referenceInverse,instance.transform)) {
                    batch.instances.push_back(instance);
                    range.meshBatch=scene.sourceMeshBatches.size();range.meshInstance=0;
                    scene.sourceMeshBatches.push_back(std::move(batch));
                }
            }
        }
        float m[16];
        for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r) m[c*4+r] = change.relative(r,c);
        NormalTransform normalTransform;
        if(!normalTransform.initialize(m)){error="singular V18 transform";return false;}
        // Use the translation path only for an exactly identity linear part.
        // Approximate rotations still use the general transform.
        const bool translation=m[0]==1.f && m[5]==1.f && m[10]==1.f && m[15]==1.f &&
            m[1]==0.f && m[2]==0.f && m[3]==0.f && m[4]==0.f && m[6]==0.f &&
            m[7]==0.f && m[8]==0.f && m[9]==0.f && m[11]==0.f;
        const V displacement{m[12],m[13],m[14]};
        auto& object=scene.sourceObjects[change.range->sourceObject];
        const AdaptedScene::Bounds oldBounds{object.mn,object.mx};
        auto dirty=adapted.shadowDirtyBounds.try_emplace(change.range->sourceObject,
            AdaptedScene::ShadowBounds{oldBounds,oldBounds}).first;
        object.mn={INF,INF,INF}; object.mx={-INF,-INF,-INF};
        bool allTranslated=translation;
        for (int j = 0; j < change.range->count; ++j) {
            auto& tri = scene.obj[size_t(change.range->first+j)];
            Obj updated;
            if(!translation || !translateTriangle(updated,tri,displacement)) {
                allTranslated=false;
                V na{}, nb{}, nc{};
                if (!normalTransform.apply(tri.n0, na) || !normalTransform.apply(tri.n1, nb) ||
                    !normalTransform.apply(tri.n2, nc)) { error = "singular V18 transform"; return false; }
                if(!makeTriangle(updated,transformPoint(m,tri.a),transformPoint(m,tri.b),transformPoint(m,tri.c),
                    na,nb,nc,tri.uv0,tri.uv1,tri.uv2,tri.mat)) {
                    error="degenerate V18 transform";return false;
                }
            }
            tri=updated;
            if(!translation) {
                object.mn={std::min(object.mn.x,tri.mn.x),std::min(object.mn.y,tri.mn.y),std::min(object.mn.z,tri.mn.z)};
                object.mx={std::max(object.mx.x,tri.mx.x),std::max(object.mx.y,tri.mx.y),std::max(object.mx.z,tri.mx.z)};
            }
        }
        if(translation) {
            if(allTranslated) {
                object.mn=oldBounds.first+displacement;object.mx=oldBounds.second+displacement;
            } else {
                // A rare degenerate/large coordinate used the general path.
                for(int j=0;j<change.range->count;++j) {
                    const auto& tri=scene.obj[size_t(change.range->first+j)];
                    object.mn={std::min(object.mn.x,tri.mn.x),std::min(object.mn.y,tri.mn.y),std::min(object.mn.z,tri.mn.z)};
                    object.mx={std::max(object.mx.x,tri.mx.x),std::max(object.mx.y,tri.mx.y),std::max(object.mx.z,tri.mx.z)};
                }
            }
        }
        dirty->second.after={object.mn,object.mx};
        if(!object.transformRevision)
            scene.gpuMovedObjectIndices.push_back(uint32_t(change.range->sourceObject));
        object.transformRevision=scene.gpuGeometryRevision+1;
        if(change.range->meshBatch<scene.sourceMeshBatches.size()){
            auto& batch=scene.sourceMeshBatches[change.range->meshBatch];
            if(change.range->meshInstance<batch.instances.size()){
                auto& inst=batch.instances[change.range->meshInstance];
                if(!instanceTransform(change.world.data(),batch.referenceInverse,inst.transform)){
                    error="singular V18 instance transform";return false;
                }
                inst.mn=object.mn;inst.mx=object.mx;inst.transformRevision=scene.gpuGeometryRevision+1;
            }
        }
        change.range->world = change.world;
    }
    for(const auto& change:changes) {
        const auto it=adapted.boxByFirstTriangle.find(uint32_t(change.range->first));
        if(it==adapted.boxByFirstTriangle.end())continue;
        auto& box=boxes[it->second];
        const auto& object=scene.sourceObjects[change.range->sourceObject];
        box.mn=object.mn;box.mx=object.mx;
    }
    adapted.transformTimings.transformsMs=milliseconds(timingStart);
    adapted.transformTimings.items=changes.size();
    for(const auto& change:changes)adapted.transformTimings.triangles+=change.range->count;
    const auto refitStart=std::chrono::steady_clock::now();
    // Only moved instances and their ancestors are refitted. Keep primitive
    // order and BVH4 topology stable for the backend's GPU representation.
    if (!changes.empty()) {
        std::vector<std::pair<int,int>> ranges;
        ranges.reserve(changes.size());
        for (const auto& change:changes) ranges.emplace_back(change.range->first,change.range->count);
        if(!adapted.refit.refit(scene,adapted.runtime->lumaTraceBvh4,ranges)) {
            error="invalid V18 hierarchy refit range";return false;
        }
    }
    adapted.transformTimings.refitMs=milliseconds(refitStart);
    const auto visibilityStart=std::chrono::steady_clock::now();
    if (!changes.empty()) {
        // Recompute visibility bounds for the affected instances only.
        std::unordered_set<uint64_t> movedIds;
        for(const auto& change:changes)
            movedIds.insert(scene.sourceObjects[change.range->sourceObject].id);
        for(const auto id:movedIds){
            const auto group=adapted.visibilityGroups.find(id);
            if(group==adapted.visibilityGroups.end())continue;
            V mn{INF,INF,INF},mx{-INF,-INF,-INF};
            for(const auto index:group->second){
                const auto& item=scene.sourceObjects[index];
                mn={std::min(mn.x,item.mn.x),std::min(mn.y,item.mn.y),std::min(mn.z,item.mn.z)};
                mx={std::max(mx.x,item.mx.x),std::max(mx.y,item.mx.y),std::max(mx.z,item.mx.z)};
            }
            for(const auto index:group->second){
                auto& item=scene.sourceObjects[index];
                item.visibilityMin=mn; item.visibilityMax=mx;
            }
        }
    }
    adapted.transformTimings.visibilityMs=milliseconds(visibilityStart);
    const auto opticalStart=std::chrono::steady_clock::now();
    // Rigid motion preserves triangle topology even for optical materials.
    // Update optical planes independently of geometry-layout invalidation.
    const bool rigid=std::all_of(changes.begin(),changes.end(),
        [](const Change& change){return rigidTransform(change.relative);});
    std::vector<size_t> opticalChanges;
    for(const auto& change:changes)
        if(change.range->opticalCandidate)opticalChanges.push_back(change.range->sourceObject);
    if(!changes.empty()) {
        if(!rigid)scene.markGpuGeometryChanged();
        else scene.markGpuObjectTransformsChanged();
    }
    if(!opticalChanges.empty()) {
        bool planesChanged=false;
        if(!adapted.opticalCatalogue ||
           !adapted.opticalCatalogue->update(*adapted.runtime,opticalChanges,scene.opticalPlanes,&planesChanged,rigid)) {
            error="V18 optical catalogue update failed";return false;
        }
        // Optical plane descriptors are derived scene parameters. Keep their
        // revision separate from the mesh layout while notifying all backends.
        if(planesChanged)++scene.gpuParametersRevision;
    }
    adapted.transformTimings.opticalMs=milliseconds(opticalStart);
    return true;
}

} // namespace cse::warp::v18backends
