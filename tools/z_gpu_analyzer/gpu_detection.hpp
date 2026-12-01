#pragma once
#include <cstdint>
namespace zgpu {
enum class Vendor { Intel, Nvidia, Amd, Other };
constexpr Vendor vendorFor(uint32_t pci){
 return pci==0x8086?Vendor::Intel:pci==0x10de?Vendor::Nvidia:(pci==0x1002||pci==0x1022)?Vendor::Amd:Vendor::Other;
}
constexpr const char* vendorName(Vendor v){
 switch(v){case Vendor::Intel:return "Intel";case Vendor::Nvidia:return "NVIDIA";case Vendor::Amd:return "AMD";default:return "Other";}
}
constexpr const char* providerName(Vendor v){
 switch(v){case Vendor::Intel:return "intel_mdapi";case Vendor::Nvidia:return "nvidia_nvml";case Vendor::Amd:return "amd_future";default:return "unsupported";}
}
constexpr bool providerAvailable(Vendor v){return v==Vendor::Intel||v==Vendor::Nvidia;}
}
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#if defined(min) || defined(max)
#error Windows min/max macros must not leak into GPU detection consumers
#endif
#include <dxgi.h>
#include <wrl/client.h>
#include <vector>
#include <string>
#include <fstream>
#include <filesystem>
#include <stdexcept>
#include <iostream>
namespace zgpu {
struct GpuAdapter{
 uint32_t index=0,vendorId=0,deviceId=0,subsystemId=0,revision=0;
 uint64_t dedicatedBytes=0,sharedBytes=0;
 LUID luid{};
 std::wstring name;
 Vendor vendor()const{return vendorFor(vendorId);}
};
inline bool sameLuid(LUID a,LUID b){return a.LowPart==b.LowPart&&a.HighPart==b.HighPart;}
inline std::string utf8(const std::wstring& s){
 if(s.empty())return {};
 int n=WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),nullptr,0,nullptr,nullptr);
 if(n<=0)return {};
 std::string r(size_t(n),'\0');WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),r.data(),n,nullptr,nullptr);return r;
}
inline std::vector<GpuAdapter> detectGpus(){
 using Microsoft::WRL::ComPtr;
 ComPtr<IDXGIFactory1> factory;
 if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))throw std::runtime_error("DXGI adapter enumeration unavailable");
 std::vector<GpuAdapter> out;
 for(UINT i=0;i<64;++i){
  ComPtr<IDXGIAdapter1> a;auto hr=factory->EnumAdapters1(i,&a);
  if(hr==DXGI_ERROR_NOT_FOUND)break;
  if(FAILED(hr))throw std::runtime_error("DXGI enumeration failed");
  DXGI_ADAPTER_DESC1 d{};if(FAILED(a->GetDesc1(&d)))continue;
  if(d.Flags&DXGI_ADAPTER_FLAG_SOFTWARE)continue;
  out.push_back({i,d.VendorId,d.DeviceId,d.SubSysId,d.Revision,uint64_t(d.DedicatedVideoMemory),uint64_t(d.SharedSystemMemory),d.AdapterLuid,d.Description});
 }
 return out;
}
inline std::string quoteCsv(const std::string&s){std::string r="\"";for(char c:s){if(c=='"')r+='"';r+=c;}return r+'"';}
inline void writeGpuInventory(const std::filesystem::path& out,const std::vector<GpuAdapter>& gpus){
 std::ofstream f(out/"gpu_inventory.csv");
 if(!f)throw std::runtime_error("Cannot write GPU inventory");
 f<<"dxgi_index,vendor,model,vendor_id,device_id,subsystem_id,revision,dedicated_bytes,shared_bytes,provider,provider_implemented\n";
 for(const auto&g:gpus){
  f<<g.index<<','<<vendorName(g.vendor())<<','<<quoteCsv(utf8(g.name))<<','<<g.vendorId<<','<<g.deviceId<<','<<g.subsystemId<<','<<g.revision<<','<<g.dedicatedBytes<<','<<g.sharedBytes<<','<<providerName(g.vendor())<<','<<providerAvailable(g.vendor())<<'\n';
  std::cout<<"GPU "<<g.index<<": "<<vendorName(g.vendor())<<" "<<utf8(g.name)<<" ["<<providerName(g.vendor())<<"]\n";
 }
}
inline const GpuAdapter& chooseGpu(const std::vector<GpuAdapter>& gpus,uint32_t index,Vendor requested=Vendor::Other){
 if(gpus.empty())throw std::runtime_error("No hardware GPU detected");
 if(index!=UINT32_MAX){
  for(const auto&g:gpus)if(g.index==index){
   if(requested!=Vendor::Other&&g.vendor()!=requested)throw std::runtime_error("Requested GPU index does not match vendor");
   return g;
  }
  throw std::runtime_error("Requested DXGI adapter does not exist");
 }
 if(requested==Vendor::Other)return gpus.front();
 const GpuAdapter* match=nullptr;
 for(const auto&g:gpus)if(g.vendor()==requested){
  if(match)throw std::runtime_error("Several GPUs from requested vendor; select explicit DXGI index with -Gpu");
  match=&g;
 }
 if(!match)throw std::runtime_error("Requested GPU vendor was not detected");
 return *match;
}
}
#endif
