#include "m3d_engine.h"

#include <cmath>
#include <iostream>
#include <limits>

namespace {
bool near(float a,float b,float tolerance=1e-4f){return std::abs(a-b)<=tolerance;}
}

int main(){
    using namespace m3d;
    unsigned checks=0;
    const auto expect=[&](bool ok,const char* name){
        ++checks;
        if(!ok)std::cerr<<"FAILED: "<<name<<'\n';
        return ok;
    };
    const float glassNormal=dielectricFresnel(1.f,1.f,1.5f);
    if(!expect(near(glassNormal,.04f),"glass normal-incidence Fresnel"))return 1;
    const float waterNormal=dielectricFresnel(1.f,1.f,1.333f);
    if(!expect(near(waterNormal,.02037f,2e-4f),"water normal-incidence Fresnel"))return 2;
    if(!expect(dielectricFresnel(.5f,1.f,1.5f)>glassNormal,"grazing reflectance rises"))return 3;
    if(!expect(near(dielectricFresnel(1.f,1.f,1.5f),
                    dielectricFresnel(1.f,1.5f,1.f)),"normal-incidence reciprocity"))return 4;
    if(!expect(near(dielectricFresnel(std::cos(50.f*PI/180.f),1.5f,1.f),1.f),
               "total internal reflection Fresnel"))return 5;
    if(!expect(dielectricFresnel(.5f,0.f,1.5f)==1.f&&
               dielectricFresnel(.5f,std::numeric_limits<float>::infinity(),1.f)==1.f&&
               dielectricFresnel(std::numeric_limits<float>::quiet_NaN(),1.f,1.5f)==1.f,
               "invalid Fresnel inputs fail closed"))return 6;

    const V incident={3.f*std::sin(30.f*PI/180.f),-3.f*std::cos(30.f*PI/180.f),0.f};
    V transmitted{};
    if(!expect(refractDielectric(incident,{0.f,1.f,0.f},1.f,1.5f,transmitted),
               "Snell refraction succeeds"))return 7;
    if(!expect(near(transmitted.x,1.f/3.f)&&near(length(transmitted),1.f),
               "Snell direction is normalized"))return 8;
    V flippedNormalResult{};
    if(!expect(refractDielectric(incident,{0.f,-1.f,0.f},1.f,1.5f,flippedNormalResult)&&
               near(flippedNormalResult.x,transmitted.x),"normal orientation is corrected"))return 9;
    const V exiting=norm({std::sin(50.f*PI/180.f),std::cos(50.f*PI/180.f),0.f});
    if(!expect(!refractDielectric(exiting,{0.f,-1.f,0.f},1.5f,1.f,transmitted),
               "total internal reflection rejects transmission"))return 10;
    if(!expect(!refractDielectric({}, {0.f,1.f,0.f},1.f,1.5f,transmitted)&&
               !refractDielectric(incident,{0.f,1.f,0.f},
                   std::numeric_limits<float>::quiet_NaN(),1.5f,transmitted),
               "invalid refraction inputs reject"))return 11;

    for(const auto values:{std::array<float,3>{.04f,0.f,1.f},
                           std::array<float,3>{.2f,.3f,.6f},
                           std::array<float,3>{.7f,1.f,0.f}}){
        const auto lobes=surfaceLobeProbabilities(values[0],values[1],values[2]);
        if(!expect(near(lobes.reflection+lobes.transmission+lobes.diffuse,1.f),
                   "surface lobe probabilities conserve energy"))return 12;
    }
    const auto invalidLobes=surfaceLobeProbabilities(
        std::numeric_limits<float>::quiet_NaN(),.5f,.5f);
    if(!expect(near(invalidLobes.reflection,1.f)&&near(invalidLobes.transmission,0.f)&&
               near(invalidLobes.diffuse,0.f),"invalid lobe inputs fail closed"))return 13;

    const V one=beerLambert({.2f,.5f,1.f},1.f);
    const V two=beerLambert({.2f,.5f,1.f},2.f);
    if(!expect(near(two.x,one.x*one.x)&&near(two.y,one.y*one.y)&&
               near(two.z,one.z*one.z),"Beer-Lambert distance composition"))return 14;
    const V clear=beerLambert({},100.f);
    if(!expect(near(clear.x,1.f)&&near(clear.y,1.f)&&near(clear.z,1.f),
               "zero absorption remains transparent"))return 15;
    const V negative=beerLambert({-1.f,-1.f,-1.f},2.f);
    if(!expect(near(negative.x,1.f)&&near(negative.y,1.f)&&near(negative.z,1.f),
               "negative coefficients do not amplify"))return 16;
    const V infinite=beerLambert({.1f,0.f,2.f},INF);
    if(!expect(near(infinite.x,0.f)&&near(infinite.y,1.f)&&near(infinite.z,0.f),
               "infinite medium path attenuates"))return 17;
    const V nanDistance=beerLambert({1.f,1.f,1.f},
                                    std::numeric_limits<float>::quiet_NaN());
    if(!expect(near(nanDistance.x,1.f),"NaN distance uses safe no-attenuation fallback"))return 18;

    if(!expect(Material{}.thinWalled&&!Material{}.reflectivityOverride&&
               near(Material{}.opticalThickness,.02f)&&
               near(Material{}.absorptionCoefficient.x,0.f),
               "legacy material optical defaults"))return 19;
    if(!expect(validCpuPbrWorkload(1,1,1)&&
               validCpuPbrWorkload(3840,2160,kMaxGiAccumulationSamples),
               "minimum and maximum accepted CPU workloads"))return 20;
    if(!expect(!validCpuPbrWorkload(3840,2160,kMaxGiAccumulationSamples+1ull)&&
               !validCpuPbrWorkload(0,1,1)&&!validCpuPbrWorkload(1,0,1)&&
               !validCpuPbrWorkload(-1,1,1)&&
               !validCpuPbrWorkload(3840,2161,1),
               "sample, dimension and pixel limits reject"))return 21;
    if(!expect(clampCpuPathBounces(0)==1&&clampCpuPathBounces(1)==1&&
               clampCpuPathBounces(8)==8&&clampCpuPathBounces(99)==8,
               "path bounce lower and upper limits"))return 22;

    std::cout<<checks<<" CPU optics and workload-boundary checks passed\n";
    return 0;
}
