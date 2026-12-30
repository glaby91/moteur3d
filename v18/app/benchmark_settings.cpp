#include "benchmark_settings.h"
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <initializer_list>
#include <utility>
#include <QSet>
#include <cmath>

namespace cse::warp::viewer {
namespace {
struct Flag { const char* name; bool render::RenderOptions::*member; };
const Flag flags[]={
    {"memorySplit",&render::RenderOptions::memorySplit},{"memoryTextures",&render::RenderOptions::memoryTextures},
    {"memoryGrid",&render::RenderOptions::memoryGrid},{"memoryShared",&render::RenderOptions::memoryShared},
    {"memoryDepth",&render::RenderOptions::memoryDepth},{"memoryTiming",&render::RenderOptions::memoryTiming},
    {"lt2Prepare",&render::RenderOptions::lt2Prepare},
    {"denoiseDirect",&render::RenderOptions::denoiseDirect},
    {"zAtmosphere",&render::RenderOptions::zAtmosphere},
    {"volumetricFog",&render::RenderOptions::volumetricFog},
    {"shadows",&render::RenderOptions::shadows},
    {"reflections",&render::RenderOptions::reflections},
    {"edgeAntialiasing",&render::RenderOptions::edgeAntialiasing},
    {"denoising",&render::RenderOptions::denoising},
    {"progressive",&render::RenderOptions::progressive},
    {"functionProfiling",&render::RenderOptions::functionProfiling},
    {"rasterCull",&render::RenderOptions::rasterCull},
    {"rasterDynamicLod",&render::RenderOptions::rasterDynamicLod},
    {"rasterHybridLight",&render::RenderOptions::rasterHybridLight},
    {"rasterColorBalance",&render::RenderOptions::rasterColorBalance},
    {"rasterFilmic",&render::RenderOptions::rasterFilmic},
    {"rasterClouds",&render::RenderOptions::rasterClouds},
    {"ssr",&render::RenderOptions::ssr},
    {"localProbes",&render::RenderOptions::localProbes},{"hybridOptics",&render::RenderOptions::hybridOptics},
    {"ssao",&render::RenderOptions::ssao},{"hdrBloom",&render::RenderOptions::hdrBloom},
    {"ssrTemporal",&render::RenderOptions::ssrTemporal},
    {"escargot",&render::RenderOptions::escargot},
    {"snailVision",&render::RenderOptions::snailVision},
    {"zReflect",&render::RenderOptions::zReflect},
    {"reflectionCull",&render::RenderOptions::reflectionCull},
    {"reflectionPrepass",&render::RenderOptions::reflectionPrepass},
    {"ze2",&render::RenderOptions::ze2},
    {"ze2Temporal",&render::RenderOptions::ze2Temporal},
    {"ze2SharedLight",&render::RenderOptions::ze2SharedLight},
    {"ze2AtomicSources",&render::RenderOptions::ze2AtomicSources},
    {"widthBucket",&render::RenderOptions::widthBucket}
};
struct Number { const char* name; unsigned render::RenderOptions::*member; int min,max; };
const Number numbers[]={
    {"msaaSamples",&render::RenderOptions::msaaSamples,1,8},
    {"sampleCount",&render::RenderOptions::sampleCount,1,256},
    {"maximumRayBounces",&render::RenderOptions::maximumRayBounces,1,8},
    {"rasterAnisotropy",&render::RenderOptions::rasterAnisotropy,1,16},
    {"rasterLodPercent",&render::RenderOptions::rasterLodPercent,10,200},
    {"lumaProfile",&render::RenderOptions::lumaProfile,1,25},
    {"computeGiProfile",&render::RenderOptions::computeGiProfile,0,2},
    {"rainMode",&render::RenderOptions::rainMode,0,2}
};
bool integer(const QJsonValue& v,int lo,int hi,int& out) {
    if(!v.isDouble())return false;
    const double n=v.toDouble();
    if(!std::isfinite(n) || n<lo || n>hi || std::floor(n)!=n)return false;
    out=int(n);return true;
}
bool oneOf(int n,std::initializer_list<int> values) {
    for(int v:values)if(n==v)return true;
    return false;
}
bool applyOptions(const QJsonObject& obj,render::RenderOptions& o,QString& error) {
    for(auto it=obj.begin();it!=obj.end();++it) {
        bool found=false;
        for(const auto& f:flags)if(it.key()==QLatin1String(f.name)) {
            if(!it.value().isBool()){error="Booléen attendu : "+it.key();return false;}
            o.*(f.member)=it.value().toBool();found=true;break;
        }
        if(found)continue;
        for(const auto& n:numbers)if(it.key()==QLatin1String(n.name)) {
            int v=0;
            if(!integer(it.value(),n.min,n.max,v) ||
               (it.key()=="msaaSamples" && !oneOf(v,{1,2,4,8})) ||
               (it.key()=="rasterAnisotropy" && !oneOf(v,{1,2,4,8,16})) ||
               (it.key()=="lumaProfile" && !oneOf(v,{1,2,25}))) {
                error="Valeur invalide : "+it.key();return false;
            }
            o.*(n.member)=unsigned(v);found=true;break;
        }
        if(found)continue;
        if(it.key()=="rainIntensity") {
            const double v=it.value().toDouble(-1);
            if(!it.value().isDouble() || !std::isfinite(v) || v<0 || v>1) {
                error="Intensité de pluie invalide";return false;
            }
            o.rainIntensity=v;continue;
        }
        if(it.key()=="zAtmosphereGain") {
            const double v=it.value().toDouble(-1);
            if(!it.value().isDouble() || !std::isfinite(v) || v<0 || v>.0066) {
                error="Gain Z-Atmosphere invalide";return false;
            }
            o.zAtmosphereGain=v;continue;
        }
        if(it.key()=="fogDensity" || it.key()=="fogBaseHeight" || it.key()=="fogHeightFalloff") {
            const double v=it.value().toDouble();
            const bool valid=it.value().isDouble() && std::isfinite(v) &&
                (it.key()=="fogDensity" ? v>=0 && v<=.08 :
                 it.key()=="fogBaseHeight" ? std::abs(v)<=1000 : v>=0 && v<=.2);
            if(!valid){error="Paramètre de brume invalide : "+it.key();return false;}
            if(it.key()=="fogDensity")o.fogDensity=v;
            else if(it.key()=="fogBaseHeight")o.fogBaseHeight=v;
            else o.fogHeightFalloff=v;
            continue;
        }
        if(it.key()=="exposure") {
            const double v=it.value().toDouble(-1);
            if(!it.value().isDouble() || !std::isfinite(v) || v<0.01 || v>32) {
                error="Exposition invalide";return false;
            }
            o.exposure=v;continue;
        }
        error="Option inconnue : "+it.key();return false;
    }
    if((o.ssr || o.localProbes) && o.zReflect){error="Z-Reflect est incompatible avec SSR et les sondes";return false;}
    if((o.ssr || o.localProbes) && o.escargot && !o.hybridOptics){
        error="La coordination des reflets est nécessaire avec Z-Escargot";return false;
    }
    if(o.ssrTemporal && !o.ssr){error="ssrTemporal nécessite ssr";return false;}
    if(o.escargot && o.zReflect){error="escargot et zReflect sont exclusifs";return false;}
    if(o.snailVision && !o.escargot){error="snailVision nécessite escargot";return false;}
    return true;
}
}
bool applyBenchmarkOptions(const QJsonObject& json, render::RenderOptions& options, QString& error) {
    error.clear();
    auto candidate=options;
    if(!applyOptions(json,candidate,error))return false;
    options=candidate;
    return true;
}
QJsonObject benchmarkOptionsJson(const render::RenderOptions& o) {
    QJsonObject result;
    for(const auto& f:flags)result.insert(QLatin1String(f.name),o.*(f.member));
    for(const auto& n:numbers)result.insert(QLatin1String(n.name),int(o.*(n.member)));
    result.insert("rainIntensity",o.rainIntensity);
    result.insert("exposure",o.exposure);result.insert("zAtmosphereGain",o.zAtmosphereGain);
    result.insert("fogDensity",o.fogDensity);result.insert("fogBaseHeight",o.fogBaseHeight);
    result.insert("fogHeightFalloff",o.fogHeightFalloff);return result;
}
bool loadBenchmarkSettings(const QString& path,BenchmarkSettings& settings,QString& error) {
    error.clear();QFile file(path);
    if(!file.open(QIODevice::ReadOnly)){error="Configuration illisible : "+path;return false;}
    if(file.size()>1024*1024){error="Configuration trop volumineuse";return false;}
    QJsonParseError parse;
    const auto doc=QJsonDocument::fromJson(file.readAll(),&parse);
    if(parse.error!=QJsonParseError::NoError || !doc.isObject()){error="JSON invalide";return false;}
    const auto root=doc.object();
    for(auto it=root.begin();it!=root.end();++it)
        if(it.key()!="schema" && it.key()!="width" && it.key()!="height" && it.key()!="variants") {
            error="Champ inconnu : "+it.key();return false;
        }
    if(root.value("schema").toInt()!=1){error="Schéma incompatible";return false;}
    BenchmarkSettings parsed;
    if(root.contains("width")!=root.contains("height") ||
       (root.contains("width") && (!integer(root.value("width"),16,7680,parsed.width) ||
                                  !integer(root.value("height"),16,4320,parsed.height)))) {
        error="Résolution invalide ou incomplète";return false;
    }
    const auto variants=root.value("variants").toArray();
    if(variants.isEmpty() || variants.size()>64){error="Il faut 1 à 64 variantes";return false;}
    QSet<QString> names;
    for(const auto& value:variants) {
        if(!value.isObject()){error="Variante invalide";return false;}
        const auto obj=value.toObject();
        for(auto it=obj.begin();it!=obj.end();++it)if(it.key()!="name" && it.key()!="options") {
            error="Champ de variante inconnu : "+it.key();return false;
        }
        BenchmarkVariant v;
        v.name=obj.value("name").toString().trimmed();
        if(v.name.isEmpty() || v.name.size()>80 || names.contains(v.name) || !obj.value("options").isObject()) {
            error="Nom de variante absent, invalide ou répété";return false;
        }
        names.insert(v.name);
        v.options.msaaSamples=1;v.options.sampleCount=1;v.options.maximumRayBounces=4;
        if(!applyOptions(obj.value("options").toObject(),v.options,error)){error=v.name+" : "+error;return false;}
        parsed.variants.push_back(v);
    }
    settings=std::move(parsed);return true;
}
}

