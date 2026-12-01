// CI-only fake NVML DLL. Never included in the release archive.
#include "nvidia_nvml.hpp"
#include <cstring>
using namespace zgpu::nvabi;
#define EXPORT extern "C" __declspec(dllexport)
EXPORT int nvmlInit_v2(){return 0;}
EXPORT int nvmlShutdown(){return 0;}
EXPORT int nvmlDeviceGetCount_v2(unsigned* n){if(!n)return 2;*n=2;return 0;}
EXPORT int nvmlDeviceGetHandleByIndex_v2(unsigned i,Device* d){if(i>1||!d)return 2;*d=reinterpret_cast<Device>(uintptr_t(i+1));return 0;}
EXPORT int nvmlDeviceGetPciInfo_v3(Device d,Pci* p){if(!p||!d)return 2;*p={};p->pciDeviceId=d==reinterpret_cast<Device>(uintptr_t(1))?0x268410deu:0x1b8010deu;p->pciSubSystemId=0x123410de;p->bus=d==reinterpret_cast<Device>(uintptr_t(1))?7:2;return 0;}
EXPORT int nvmlDeviceGetUtilizationRates(Device d,Util* u){if(!u)return 2;u->gpu=d==reinterpret_cast<Device>(uintptr_t(1))?92:42;u->memory=35;return 0;}
EXPORT int nvmlDeviceGetMemoryInfo(Device,Memory* m){if(!m)return 2;m->total=8ull<<30;m->used=2ull<<30;m->free=6ull<<30;return 0;}
EXPORT int nvmlDeviceGetClockInfo(Device,unsigned type,unsigned* v){if(type>2||!v)return 2;*v=1000+type*100;return 0;}
EXPORT int nvmlDeviceGetTemperature(Device,unsigned,unsigned* v){*v=60;return 0;}
EXPORT int nvmlDeviceGetPowerUsage(Device,unsigned* v){*v=125000;return 0;}
EXPORT int nvmlDeviceGetPerformanceState(Device,unsigned* v){*v=2;return 0;}
EXPORT int nvmlDeviceGetPcieThroughput(Device,unsigned type,unsigned* v){*v=type==0?1000:2000;return 0;}
EXPORT int nvmlDeviceGetEncoderUtilization(Device,unsigned*,unsigned*){return 3;}
EXPORT int nvmlDeviceGetDecoderUtilization(Device,unsigned* v,unsigned* period){*v=12;*period=1000000;return 0;}
EXPORT int nvmlDeviceGetFanSpeed(Device,unsigned* v){*v=UINT32_MAX;return 0;}
EXPORT int nvmlSystemGetDriverVersion(char* s,unsigned n){if(n<8)return 7;std::memcpy(s,"fixture",8);return 0;}
EXPORT int nvmlDeviceGetCudaComputeCapability(Device,int* a,int* b){*a=8;*b=9;return 0;}
