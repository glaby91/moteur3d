#include "nvidia_nvml.hpp"
#include <sstream>
#include <iostream>
using namespace zgpu;
void require(bool v){if(!v)throw std::runtime_error("NVML fixture assertion failed");}
int wmain(int argc,wchar_t**argv){
 try{
  require(argc==2);
  auto fixture=[&]{auto h=LoadLibraryExW(argv[1],nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);require(h!=nullptr);return h;};
  GpuAdapter a{},b{},intel{};a.vendorId=b.vendorId=0x10de;a.deviceId=0x2684;b.deviceId=0x1b80;a.subsystemId=b.subsystemId=0x123410de;intel.vendorId=0x8086;intel.deviceId=0x5916;
  intel.index=0;b.index=1;a.index=2;
  const std::vector<GpuAdapter> hybrid{intel,a};
  require(chooseGpu(hybrid,UINT32_MAX,Vendor::Nvidia).index==2);
  require(chooseGpu(hybrid,UINT32_MAX).index==0);
  require(chooseGpu(hybrid,2,Vendor::Nvidia).index==2);
  bool wrong=false;try{chooseGpu(hybrid,0,Vendor::Nvidia);}catch(const std::runtime_error&){wrong=true;}require(wrong);
  wrong=false;try{chooseGpu({intel},UINT32_MAX,Vendor::Nvidia);}catch(const std::runtime_error&){wrong=true;}require(wrong);
  wrong=false;try{chooseGpu({intel,a,b},UINT32_MAX,Vendor::Nvidia);}catch(const std::runtime_error&){wrong=true;}require(wrong);
  std::ostringstream meta;
  {NvidiaNvml nv;nv.open(a,{intel,b,a},meta,fixture());auto v=nv.read();
   require(v[0]==92&&v[1]==35&&v[2]==double(2ull<<30)&&v[3]==double(8ull<<30)&&v[4]==double(6ull<<30));
   require(v[5]==1000&&v[6]==1100&&v[7]==1200&&v[8]==60&&v[9]==125&&v[10]==2&&v[11]==1000&&v[12]==2000);
   require(std::isnan(v[13])&&v[14]==12&&std::isnan(v[15]));
   require(meta.str().find("nvml_index,0")!=std::string::npos);
  }
  {NvidiaNvml nv;nv.open(b,{intel,a,b},meta,fixture());require(nv.read()[0]==42);}
  bool rejected=false;try{NvidiaNvml nv;nv.open(a,{a,a},meta,fixture());}catch(const std::runtime_error&){rejected=true;}require(rejected);
  rejected=false;try{NvidiaNvml nv;a.deviceId=0xffff;nv.open(a,{a,b},meta,fixture());}catch(const std::runtime_error&){rejected=true;}require(rejected);
  std::cout<<"NVML fake driver: PCI mapping, metrics, unavailable values and ambiguity checks passed (no hardware measurements)\n";return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
