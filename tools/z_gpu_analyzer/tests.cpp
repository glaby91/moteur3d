#include "analysis.hpp"
#include "calibration_plan.hpp"
#include "gpu_detection.hpp"
#include "nvidia_nvml.hpp"
#include <iostream>
#include <random>
#include <stdexcept>
using namespace zgpu;
void check(bool x){if(!x)throw std::runtime_error("failed");}
int main(){
 check(vendorFor(0x8086)==Vendor::Intel);check(vendorFor(0x10de)==Vendor::Nvidia);check(vendorFor(0x1002)==Vendor::Amd);check(vendorFor(0x1234)==Vendor::Other);check(providerAvailable(Vendor::Nvidia)&&!providerAvailable(Vendor::Amd));
 NvPciIdentity target{0x268410de,0x1234};check(uniqueNvMatch(target,{{0x268410de,0x1234},{0x268410de,0x9999}})==0);check(uniqueNvMatch(target,{{0x268410de,0},{0x268410de,0x1234}})==-1);check(uniqueNvMatch(target,{{0x123410de,0x1234}})==-1);NvStat nv;nv.add(20,true);nv.add(80,true);nv.add(101,true);nv.add(-1,true);check(nv.count==2&&nv.mean()==50&&nv.peak==80);
 check(commandsPerBatch(Load::Idle,false)==0&&commandsPerBatch(Load::PixelAlu,false)==2&&commandsPerBatch(Load::ComputeAlu,false)==4&&commandsPerBatch(Load::ComputeAlu,true)==2);
 RawClockCoverage raw;raw.add(UINT32_MAX-9,100);raw.add(10,100);check(raw.ticks==20&&raw.reports==2&&raw.largeGaps==0);raw.add(1000,100);check(raw.largeGaps==1&&raw.ticks==20);check(coverageOk(.9)&&!coverageOk(.05)&&!coverageOk(1.3));
 check(calibrationPlan.size()==13);check(validInterval(1000000,1000000));check(!validInterval(0,1));check(!validInterval(1,10000000));CalibrationStat q;q.add(20,1000,1000,true);q.add(80,3000,3000,true);q.add(200,1000,1000,true);check(q.count==2&&q.mean()==65&&q.peak==80);
 check(subslice("SamplerBusySubslice0")==0);check(location("Sampler02OutputReady","").ss==2);check(location("Sampler01InputAvailable","Slice0 Subslice1 Input Available").slice==0);check(location("PSThread00ReadyForDispatch","").ss==0);check(location("NonPSThread02ReadyForDispatch","").ss==2);check(location("ThreadHeader01ReadyPort0","").ss==1);check(location("Pass02","").ss==-1);check(location("Sampler12InputAvailable","").slice==1);check(location("Sampler12InputAvailable","").ss==2);check(location("Sampler02OutputReady","Slice1 Subslice0").slice==1);check(location("Sampler02OutputReady","Slice1 Subslice0").ss==0);check(subslice("EuActive")==-1);check(subslice("SubsliceCount")==-1);check(subslice("Subslice999999999")==-1);check(indexed("subslice2","slice")==-1);
 check(module("SamplerBusy")=="sampler");check(std::string(signal("Sampler00InputAvailable"))=="availability (high=available)");check(std::string(signal("PSThread01ReadyForDispatch"))=="readiness (not stall)");check(std::string(signal("EuStall"))=="stall (observed)");check(module("ThreadDispatcher")=="dispatcher");check(module("L3Read")=="cache");
 check(std::string(level(99,"%"))=="high");check(std::string(level(999,"events"))=="n/a");check(std::string(level(101,"%"))=="n/a");
 check(csv("a,\"b")=="\"a,\"\"b\"");
 check(validShape(1,0,256));check(!validShape(2048,1,256));check(!validShape(UINT32_MAX,1,256));check(!validShape(1,0,4097));
 std::mt19937 gen(620);uint64_t assertions=0;
 for(unsigned i=0;i<100000;++i){auto a=gen()%4096,b=gen()%4096,c=gen()%8192;check(validShape(a,b,c)==(a>0&&uint64_t(a)+b<=2048&&c>0&&c<=4096));++assertions;
  Mean m;double x=gen()%100,y=gen()%100;m.add(x);m.add(y);m.add(std::numeric_limits<double>::quiet_NaN());check(m.n==2&&m.mean()==(x+y)/2&&m.maximum==std::max(x,y));++assertions;
  auto ss=gen()%64;check(subslice("Sampler_SubSlice_"+std::to_string(ss))==int(ss));++assertions;
 }
 std::cout<<assertions<<" deterministic assertions passed\n";
}
