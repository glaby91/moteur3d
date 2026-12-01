#pragma once
#include "gpu_detection.hpp"
#include <array>
#include <cmath>
#include <cstddef>
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
namespace zgpu {
struct NvPciIdentity {uint32_t device=0,subsystem=0;};
inline bool nvPciMatches(NvPciIdentity a,NvPciIdentity b){
 return a.device==b.device&&(!a.subsystem||!b.subsystem||a.subsystem==b.subsystem);
}
inline int uniqueNvMatch(NvPciIdentity target,const std::vector<NvPciIdentity>& devices){
 int found=-1;for(size_t i=0;i<devices.size();++i)if(nvPciMatches(target,devices[i])){if(found>=0)return -1;found=static_cast<int>(i);}return found;
}
inline bool validNvValue(double v,bool percent){return std::isfinite(v)&&v>=0&&(!percent||v<=100);}
struct NvStat{
 double sum=0,peak=0;uint64_t count=0;
 void add(double v,bool percent){if(validNvValue(v,percent)){sum+=v;peak=std::max(peak,v);++count;}}
 double mean()const{return count?sum/double(count):std::numeric_limits<double>::quiet_NaN();}
};
inline constexpr unsigned nvPollFloorMs=250;
}
#ifdef _WIN32
#include <shlobj.h>
#include <cstring>
namespace zgpu {
// Stable NVML C ABI subset, Windows x64 only. No CUDA runtime, SDK or DLL redistributed.
// Reference: NVIDIA NVML R550 device queries and nvmlPciInfo_t.
namespace nvabi {
using Device=void*;
struct Pci {char legacy[16];unsigned domain,bus,device,pciDeviceId,pciSubSystemId;char busId[32];};
struct Util{unsigned gpu,memory;};
struct Memory{unsigned long long total,free,used;};
static_assert(sizeof(Pci)==68&&offsetof(Pci,pciDeviceId)==28&&offsetof(Pci,busId)==36);
static_assert(sizeof(Util)==8&&sizeof(Memory)==24);
using Init=int(*)();using Count=int(*)(unsigned*);using GetDevice=int(*)(unsigned,Device*);
using GetPci=int(*)(Device,Pci*);using GetText=int(*)(Device,char*,unsigned);
using SystemText=int(*)(char*,unsigned);using GetUtil=int(*)(Device,Util*);
using GetMemory=int(*)(Device,Memory*);using GetUnsigned=int(*)(Device,unsigned*);
using GetEnumUnsigned=int(*)(Device,unsigned,unsigned*);
using GetVideo=int(*)(Device,unsigned*,unsigned*);
using GetCapability=int(*)(Device,int*,int*);
}
struct NvMetric {const char* name;const char* unit;const char* module;const char* signal;};
inline constexpr std::array<NvMetric,16> nvMetrics{{
 {"GpuBusy","percent","execution","device activity; not SM occupancy"},
 {"MemoryBusy","percent","memory","time reading or writing device memory; not bandwidth percent"},
 {"VramUsed","bytes","memory","NVML framebuffer allocation"},
 {"VramTotal","bytes","memory","NVML framebuffer capacity"},
 {"VramFree","bytes","memory","NVML framebuffer free"},
 {"GraphicsClock","MHz","execution","clock"},
 {"SMClock","MHz","execution","clock; not SM activity"},
 {"MemoryClock","MHz","memory","clock"},
 {"Temperature","C","thermal","temperature"},
 {"Power","W","power","reported board or GPU power"},
 {"PState","number","power","performance state"},
 {"PcieTx","KB/s","bus","PCIe transfer rate; not VRAM bandwidth"},
 {"PcieRx","KB/s","bus","PCIe transfer rate; not VRAM bandwidth"},
 {"EncoderBusy","percent","video","video encoder activity"},
 {"DecoderBusy","percent","video","video decoder activity"},
 {"FanSpeed","percent","thermal","reported fan speed"}
}};
using NvValues=std::array<double,nvMetrics.size()>;
class NvidiaNvml {
 HMODULE dll=nullptr;bool initialized=false;nvabi::Device device=nullptr;
 template<class T>T sym(const char* name)const{return reinterpret_cast<T>(GetProcAddress(dll,name));}
 nvabi::Init shutdown=nullptr;nvabi::GetUtil util=nullptr;nvabi::GetMemory memory=nullptr;
 nvabi::GetEnumUnsigned clock=nullptr,temp=nullptr,pcie=nullptr;
 nvabi::GetUnsigned power=nullptr,pstate=nullptr,fan=nullptr;
 nvabi::GetVideo encoder=nullptr,decoder=nullptr;
 static HMODULE loadDriver(){
  auto h=LoadLibraryExW(L"nvml.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);if(h)return h;
  wchar_t folder[MAX_PATH]{};if(SUCCEEDED(SHGetFolderPathW(nullptr,CSIDL_PROGRAM_FILES,nullptr,SHGFP_TYPE_CURRENT,folder))){
   const auto path=std::filesystem::path(folder)/L"NVIDIA Corporation"/L"NVSMI"/L"nvml.dll";
   return LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
  }return nullptr;
 }
 void close(){if(initialized&&shutdown)shutdown();initialized=false;device=nullptr;if(dll)FreeLibrary(dll);dll=nullptr;}
public:
 NvidiaNvml()=default;
 ~NvidiaNvml(){close();}
 NvidiaNvml(const NvidiaNvml&)=delete;NvidiaNvml& operator=(const NvidiaNvml&)=delete;
 void open(const GpuAdapter& selected,const std::vector<GpuAdapter>& dxgi,std::ostream& meta,HMODULE fixture=nullptr){
  if(dll)throw std::runtime_error("NVML already open");
  dll=fixture?fixture:loadDriver();if(!dll)throw std::runtime_error("NVIDIA driver NVML library unavailable");
  auto init=sym<nvabi::Init>("nvmlInit_v2");if(!init)init=sym<nvabi::Init>("nvmlInit");shutdown=sym<nvabi::Init>("nvmlShutdown");
  auto count=sym<nvabi::Count>("nvmlDeviceGetCount_v2");auto get=sym<nvabi::GetDevice>("nvmlDeviceGetHandleByIndex_v2");auto pci=sym<nvabi::GetPci>("nvmlDeviceGetPciInfo_v3");
  // Legacy init/count/index are safe equivalents here; still verify PCI identity.
  if(!count)count=sym<nvabi::Count>("nvmlDeviceGetCount");
  if(!get)get=sym<nvabi::GetDevice>("nvmlDeviceGetHandleByIndex");
  if(!init||!shutdown||!count||!get||!pci)throw std::runtime_error("Required NVML entry points unavailable; use a compatible NVIDIA driver (R470 or newer recommended)");
  if(init()!=0)throw std::runtime_error("NVML initialization failed");initialized=true;
  NvPciIdentity target{(selected.deviceId<<16)|selected.vendorId,selected.subsystemId};
  std::vector<NvPciIdentity> dxIds;
  for(const auto&g:dxgi)if(g.vendor()==Vendor::Nvidia)dxIds.push_back({(g.deviceId<<16)|g.vendorId,g.subsystemId});
  if(uniqueNvMatch(target,dxIds)<0)throw std::runtime_error("Ambiguous identical DXGI NVIDIA adapters; no guessed NVML association");
  unsigned n=0;if(count(&n)!=0||!n||n>64)throw std::runtime_error("NVML device inventory failed");
  std::vector<NvPciIdentity> ids;std::vector<nvabi::Device> handles;std::vector<nvabi::Pci> pcis;
  for(unsigned i=0;i<n;++i){nvabi::Device d=nullptr;nvabi::Pci p{};if(get(i,&d)!=0||!d||pci(d,&p)!=0)throw std::runtime_error("Cannot safely identify all NVML devices");ids.push_back({p.pciDeviceId,p.pciSubSystemId});handles.push_back(d);pcis.push_back(p);}
  const int index=uniqueNvMatch(target,ids);if(index<0)throw std::runtime_error("No unique matching NVIDIA PCI device");
  device=handles[size_t(index)];const auto& p=pcis[size_t(index)];
  meta<<"nvml_index,"<<index<<"\nnvml_pci_bus,"<<p.bus<<"\nnvml_pci_device,"<<p.device<<"\n";
  auto sys=sym<nvabi::SystemText>("nvmlSystemGetDriverVersion");char driver[96]{};
  if(sys&&sys(driver,sizeof(driver))==0){driver[sizeof(driver)-1]=0;meta<<"driver_version,"<<quoteCsv(driver)<<'\n';}
  auto cap=sym<nvabi::GetCapability>("nvmlDeviceGetCudaComputeCapability");int major=0,minor=0;
  if(cap&&cap(device,&major,&minor)==0)meta<<"compute_capability,"<<major<<'.'<<minor<<'\n';
  util=sym<nvabi::GetUtil>("nvmlDeviceGetUtilizationRates");memory=sym<nvabi::GetMemory>("nvmlDeviceGetMemoryInfo");
  clock=sym<nvabi::GetEnumUnsigned>("nvmlDeviceGetClockInfo");temp=sym<nvabi::GetEnumUnsigned>("nvmlDeviceGetTemperature");pcie=sym<nvabi::GetEnumUnsigned>("nvmlDeviceGetPcieThroughput");
  power=sym<nvabi::GetUnsigned>("nvmlDeviceGetPowerUsage");pstate=sym<nvabi::GetUnsigned>("nvmlDeviceGetPerformanceState");fan=sym<nvabi::GetUnsigned>("nvmlDeviceGetFanSpeed");
  encoder=sym<nvabi::GetVideo>("nvmlDeviceGetEncoderUtilization");decoder=sym<nvabi::GetVideo>("nvmlDeviceGetDecoderUtilization");
  meta<<"nvml_scope,whole_adapter\nnvml_internal_unit_counters,unavailable\n";meta.flush();
 }
 NvValues read()const{
  NvValues out;out.fill(std::numeric_limits<double>::quiet_NaN());
  if(!device)return out;
  nvabi::Util u{};if(util&&util(device,&u)==0){if(u.gpu<=100)out[0]=u.gpu;if(u.memory<=100)out[1]=u.memory;}
  nvabi::Memory m{};if(memory&&memory(device,&m)==0&&m.total>0&&m.used<=m.total&&m.free<=m.total){out[2]=double(m.used);out[3]=double(m.total);out[4]=double(m.free);}
  auto readEnum=[&](size_t i,nvabi::GetEnumUnsigned f,unsigned key){unsigned v=0;if(f&&f(device,key,&v)==0&&v!=UINT32_MAX)out[i]=v;};
  auto readUnsigned=[&](size_t i,nvabi::GetUnsigned f,double scale=1.){unsigned v=0;if(f&&f(device,&v)==0&&v!=UINT32_MAX)out[i]=v*scale;};
  readEnum(5,clock,0);readEnum(6,clock,1);readEnum(7,clock,2);readEnum(8,temp,0);
  readUnsigned(9,power,.001);readUnsigned(10,pstate);if(out[10]>15)out[10]=std::numeric_limits<double>::quiet_NaN();
  readEnum(11,pcie,0);readEnum(12,pcie,1);
  unsigned v=0,period=0;if(encoder&&encoder(device,&v,&period)==0&&v<=100)out[13]=v;
  v=0;period=0;if(decoder&&decoder(device,&v,&period)==0&&v<=100)out[14]=v;
  readUnsigned(15,fan);if(out[15]>100)out[15]=std::numeric_limits<double>::quiet_NaN();
  return out;
 }
};
}
#endif
