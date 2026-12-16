#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <setupapi.h>
#include <initguid.h>
#include <devguid.h>
#include <devpkey.h>
#include <metrics_discovery_api.h>
#include "analysis.hpp"
#include "weighted_metrics.hpp"
#include "gpu_detection.hpp"
#include "calibration_workload.hpp"
#include "nvidia_nvml.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <chrono>
#include <thread>
#include <memory>
#include <stdexcept>
#include <cwchar>
#include <cstdlib>
#include <sstream>
#include <iterator>
#include <cerrno>
#include <set>
#include <map>
#include <string_view>
namespace fs=std::filesystem;
namespace md=MetricsDiscovery;
using Clock=std::chrono::steady_clock;
static volatile LONG interrupted=0;
BOOL WINAPI ctrl(DWORD code){if(code==CTRL_C_EVENT||code==CTRL_BREAK_EVENT){InterlockedExchange(&interrupted,1);return TRUE;}return FALSE;}
std::string str(const char* x){if(!x)return {};size_t n=0;while(n<2048&&x[n])++n;return std::string(x,n);}
uint64_t ownCpu100ns(){FILETIME a{},b{},k{},u{};if(!GetProcessTimes(GetCurrentProcess(),&a,&b,&k,&u))return 0;auto q=[](FILETIME t){return (uint64_t(t.dwHighDateTime)<<32)|t.dwLowDateTime;};return q(k)+q(u);}
uint32_t number(const wchar_t* x,uint32_t lo,uint32_t hi){
 if(!x||!*x||std::any_of(x,x+std::wcslen(x),[](wchar_t c){return c<L'0'||c>L'9';}))throw std::runtime_error("invalid numeric option");
 wchar_t* e=nullptr;errno=0;auto n=std::wcstoul(x,&e,10);
 if(errno||!e||e==x||*e||n<lo||n>hi)throw std::runtime_error("invalid numeric option");return uint32_t(n);
}
struct Opt{fs::path out,stop;uint32_t parent=0,pid=0,period=100,window=2000,seconds=1800,adapter=UINT32_MAX,sets=12,gpu=UINT32_MAX;bool list=false,detect=false,calibration=false,shaderCheck=false,workloadSmoke=false;std::string focus;zgpu::Vendor requestedVendor=zgpu::Vendor::Other;};
Opt parse(int argc,wchar_t**argv){Opt o;for(int i=1;i<argc;++i){std::wstring a=argv[i];
 if(a==L"--list"){o.list=true;continue;}
 if(a==L"--detect"){o.detect=true;continue;}
 if(a==L"--calibrate"){o.calibration=true;continue;}
 if(a==L"--shader-check"){o.shaderCheck=true;continue;}
 if(a==L"--workload-smoke"){o.workloadSmoke=true;continue;}
 if(i+1>=argc)throw std::runtime_error("missing option value");
 auto v=argv[++i];if(a==L"--out")o.out=v;else if(a==L"--stop-file")o.stop=v;
 else if(a==L"--parent")o.parent=number(v,1,UINT32_MAX);else if(a==L"--pid")o.pid=number(v,1,UINT32_MAX);
 else if(a==L"--period-ms")o.period=number(v,20,1000);else if(a==L"--window-ms")o.window=number(v,500,30000);
 else if(a==L"--seconds")o.seconds=number(v,1,14400);else if(a==L"--adapter")o.adapter=number(v,0,63);
 else if(a==L"--sets")o.sets=number(v,1,zgpu::maxSets);
 else if(a==L"--gpu")o.gpu=number(v,0,63);
 else if(a==L"--vendor"){const std::wstring name=v;if(name==L"nvidia")o.requestedVendor=zgpu::Vendor::Nvidia;else if(name==L"intel")o.requestedVendor=zgpu::Vendor::Intel;else throw std::runtime_error("invalid vendor selection");}
 else if(a==L"--set"){std::wstring w=v;if(w.empty()||w.size()>128||std::any_of(w.begin(),w.end(),[](wchar_t c){return c<32||c>126;}))throw std::runtime_error("invalid metric set name");for(wchar_t c:w)o.focus.push_back(static_cast<char>(c));}
 else throw std::runtime_error("unknown option");
 }if(o.shaderCheck||o.workloadSmoke)return o;
 if(o.out.empty()||o.window<o.period*4)throw std::runtime_error("--out required; group window must be >=4 periods");
 if(o.calibration&&(o.pid||!o.focus.empty()||o.list||o.detect))throw std::runtime_error("Calibration is an independent whole-adapter workload");return o;}
struct Handle{HANDLE h=nullptr;~Handle(){if(h)CloseHandle(h);}};
HMODULE driver(){
 if(auto h=LoadLibraryExW(L"igdmd64.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32))return h;
 HDEVINFO devices=SetupDiGetClassDevsW(&GUID_DEVCLASS_DISPLAY,nullptr,nullptr,DIGCF_PRESENT);
 if(devices==INVALID_HANDLE_VALUE)return nullptr;
 HMODULE h=nullptr;
 for(DWORD i=0;!h;++i){SP_DEVINFO_DATA info{};info.cbSize=sizeof(info);if(!SetupDiEnumDeviceInfo(devices,i,&info))break;
  wchar_t hw[2048]{},inf[1024]{},store[4096]{};DEVPROPTYPE type=0;
  if(!SetupDiGetDevicePropertyW(devices,&info,&DEVPKEY_Device_HardwareIds,&type,reinterpret_cast<PBYTE>(hw),sizeof(hw),nullptr,0))continue;
  if(_wcsnicmp(hw,L"PCI\\VEN_8086&DEV_",17)!=0)continue;
  if(!SetupDiGetDevicePropertyW(devices,&info,&DEVPKEY_Device_DriverInfPath,&type,reinterpret_cast<PBYTE>(inf),sizeof(inf),nullptr,0))continue;
  if(!SetupGetInfDriverStoreLocationW(inf,nullptr,nullptr,store,DWORD(std::size(store)),nullptr))continue;
  auto path=fs::path(store).parent_path()/L"igdmd64.dll";
  h=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR|LOAD_LIBRARY_SEARCH_SYSTEM32);
 }
 SetupDiDestroyDeviceInfoList(devices);return h;
}
struct Device{
 HMODULE dll=nullptr;md::IAdapterGroup_1_6* group=nullptr;md::IAdapter_1_6* adapter=nullptr;
 md::IMetricsDevice_1_5* modern=nullptr;md::IMetricsDevice_1_1* dev=nullptr;
 using OpenGroup=md::TCompletionCode(MD_STDCALL*)(md::IAdapterGroup_1_6**);
 using OpenLegacy=md::TCompletionCode(MD_STDCALL*)(md::IMetricsDevice_1_0**);
 using CloseLegacy=md::TCompletionCode(MD_STDCALL*)(md::IMetricsDevice_1_0*);
 CloseLegacy closeLegacy=nullptr;
 uint32_t deviceId=0;std::string name;bool legacy=false;
 ~Device(){if(adapter&&modern)adapter->CloseMetricsDevice(modern);else if(dev&&closeLegacy)closeLegacy(dev);if(group)group->Close();if(dll)FreeLibrary(dll);}
 void open(uint32_t requested,const zgpu::GpuAdapter& selected){
  dll=driver();if(!dll)throw std::runtime_error("Intel igdmd64.dll unavailable in installed driver");
  auto fn=reinterpret_cast<OpenGroup>(GetProcAddress(dll,"OpenAdapterGroup"));
  if(fn&&fn(&group)==md::CC_OK&&group){
   auto p=group->GetParams();if(!p||p->Version.MajorNumber!=1||p->Version.MinorNumber<6||p->AdapterCount>64)throw std::runtime_error("unsupported adapter API");
   for(uint32_t i=0;i<p->AdapterCount;++i){auto a=group->GetAdapter(i);auto v=a?a->GetParams():nullptr;if(!v||v->VendorId!=0x8086)continue;
    std::cout<<"Intel adapter "<<i<<" "<<str(v->ShortName)<<" device 0x"<<std::hex<<v->DeviceId<<std::dec<<"\n";
    if(!adapter&&(requested==UINT32_MAX||requested==i)&&v->DeviceId==selected.deviceId&&v->SystemId.Type==md::ADAPTER_ID_TYPE_LUID&&v->SystemId.Luid.LowPart==selected.luid.LowPart&&v->SystemId.Luid.HighPart==selected.luid.HighPart){adapter=a;deviceId=v->DeviceId;name=str(v->ShortName);}
   }
   if(!adapter||adapter->OpenMetricsDevice(&modern)!=md::CC_OK||!modern)throw std::runtime_error("cannot open selected Intel adapter");
   dev=modern;
  }else{
   if(requested!=UINT32_MAX)throw std::runtime_error("legacy API cannot select an adapter");
   auto op=reinterpret_cast<OpenLegacy>(GetProcAddress(dll,"OpenMetricsDevice"));
   closeLegacy=reinterpret_cast<CloseLegacy>(GetProcAddress(dll,"CloseMetricsDevice"));
   md::IMetricsDevice_1_0* raw=nullptr;
   if(!op||!closeLegacy||op(&raw)!=md::CC_OK||!raw)throw std::runtime_error("MDAPI open failed");
   auto p=raw->GetParams();
   if(!p||p->Version.MajorNumber!=1||p->Version.MinorNumber<1){closeLegacy(raw);throw std::runtime_error("MDAPI >=1.1 required");}
   dev=static_cast<md::IMetricsDevice_1_1*>(raw);legacy=true;name=str(p->DeviceName);
   auto pci=dev->GetGlobalSymbolValueByName("PciDeviceId");if(!pci||pci->ValueType!=md::VALUE_TYPE_UINT32||pci->ValueUInt32!=selected.deviceId)throw std::runtime_error("Legacy MDAPI adapter cannot be matched");deviceId=selected.deviceId;
  }
  auto p=dev->GetParams();
  if(!p||p->Version.MajorNumber!=1||p->Version.MinorNumber<1||p->ConcurrentGroupsCount>256)throw std::runtime_error("unsupported MDAPI version");
 }
};
struct Metric{std::string name,unit,desc,module;int slice=-1,ss=-1;unsigned hw=0;};
struct Set{md::IConcurrentGroup_1_1* group=nullptr;md::IMetricSet_1_1* set=nullptr;std::string groupName,name;std::vector<Metric> metrics;uint32_t stride=0,info=0;bool kblTimeLayout=false;};
std::vector<Set> enumerate(Device& d,std::ostream& out){
 std::vector<Set> sets;uint32_t inventoryEntries=0,inventorySets=0;out<<"group,set,metric,unit,hw_unit,slice,subslice,module,description,stream_eligible\n";
 auto p=d.dev->GetParams();for(uint32_t g=0;g<p->ConcurrentGroupsCount;++g){
  auto group=d.dev->GetConcurrentGroup(g);auto gp=group?group->GetParams():nullptr;if(!gp||gp->MetricSetsCount>4096)continue;
  for(uint32_t i=0;i<gp->MetricSetsCount;++i){
   if(inventorySets>=1024||inventoryEntries>=65536){std::cerr<<"Inventory safety limit reached; remaining sets not inspected\n";return sets;}
   ++inventorySets;
   auto s=group->GetMetricSet(i);auto sp=s?s->GetParams():nullptr;if(!sp)continue;
   bool stream=(gp->MeasurementTypeMask&md::MEASUREMENT_TYPE_SNAPSHOT_IO)&&(sp->ApiMask&md::API_TYPE_IOSTREAM);
   if(stream&&s->SetApiFiltering(md::API_TYPE_IOSTREAM)!=md::CC_OK)stream=false;
   sp=s->GetParams();if(!sp||(stream&&!zgpu::validShape(sp->MetricsCount,sp->InformationCount,sp->RawReportSize)))continue;
   if(sp->MetricsCount>zgpu::maxMetrics||sp->MetricsCount>65536u-inventoryEntries)continue;
   inventoryEntries+=sp->MetricsCount;
   Set v;v.group=group;v.set=s;v.groupName=str(gp->SymbolName);v.name=str(sp->SymbolName);v.stride=sp->RawReportSize;v.info=sp->InformationCount;
   // Intel KBL OA format: QueryBeginTime is raw timestamp dword at offset 4.
   // Restrict raw-clock diagnostics to verified Kaby Lake GT2 device and 256-byte reports.
   if(stream&&d.deviceId==0x5916&&v.stride==256){for(uint32_t k=0;k<v.info;++k){auto in=s->GetInformation(k);auto ip=in?in->GetParams():nullptr;if(ip&&str(ip->SymbolName)=="QueryBeginTime"&&ip->InfoType==md::INFORMATION_TYPE_TIMESTAMP&&str(ip->InfoUnits)=="ns")v.kblTimeLayout=true;}}
   for(uint32_t j=0;j<sp->MetricsCount;++j){auto m=s->GetMetric(j);auto mp=m?m->GetParams():nullptr;Metric x;
    if(mp){x.name=str(mp->SymbolName);x.unit=str(mp->MetricResultUnits);x.desc=str(mp->LongName);x.hw=unsigned(mp->HwUnitType);
     // A generic HW_UNIT_SUBSLICE alone is NOT an individual physical index.
     if(mp->HwUnitType==md::HW_UNIT_SUBSLICE||mp->HwUnitType==md::HW_UNIT_SUBSLICE_BANK){auto loc=zgpu::location(x.name,str(mp->ShortName));x.slice=loc.slice;x.ss=loc.ss;}
     x.module=zgpu::module(x.name+" "+str(mp->GroupName));}
    else x.name="unavailable_"+std::to_string(j);
    out<<zgpu::csv(v.groupName)<<','<<zgpu::csv(v.name)<<','<<zgpu::csv(x.name)<<','<<zgpu::csv(x.unit)<<','<<x.hw<<','<<x.slice<<','<<x.ss<<','<<zgpu::csv(x.module)<<','<<zgpu::csv(x.desc)<<','<<stream<<'\n';
    v.metrics.push_back(std::move(x));
   }
   if(stream&&sets.size()<zgpu::maxSets)sets.push_back(std::move(v));
  }
 }
 // Prefer sets exposing explicitly named subslices, then broad render overview.
 auto rank=[](const Set& a){unsigned n=0;for(auto& m:a.metrics)n+=m.ss>=0?10: m.module!="other"?1:0;return n;};
 std::stable_sort(sets.begin(),sets.end(),[&](const Set&a,const Set&b){return rank(a)>rank(b);});return sets;
}
double value(const md::TTypedValue_1_0& v){switch(v.ValueType){
 case md::VALUE_TYPE_UINT32:return v.ValueUInt32;case md::VALUE_TYPE_UINT64:return double(v.ValueUInt64);
 case md::VALUE_TYPE_FLOAT:return v.ValueFloat;case md::VALUE_TYPE_BOOL:return v.ValueBool?1:0;default:return std::numeric_limits<double>::quiet_NaN();}}
void printValue(std::ostream& o,const md::TTypedValue_1_0& v){switch(v.ValueType){
 case md::VALUE_TYPE_UINT32:o<<v.ValueUInt32;break;case md::VALUE_TYPE_UINT64:o<<v.ValueUInt64;break;
 case md::VALUE_TYPE_FLOAT:if(std::isfinite(v.ValueFloat))o<<v.ValueFloat;break;case md::VALUE_TYPE_BOOL:o<<(v.ValueBool?1:0);break;default:break;}}
struct Stream{md::IConcurrentGroup_1_0* g=nullptr;md::TCompletionCode close(){if(!g)return md::CC_OK;auto p=g;g=nullptr;return p->CloseIoStream();}~Stream(){close();}};
int runCalibration(const Opt& o,const zgpu::GpuAdapter& gpu,std::vector<Set>& sets,std::ostream& meta,std::ostream& events,Clock::time_point runBegin,double timestampHz){
 std::ofstream phases(o.out/"calibration_phases.csv"),metrics(o.out/"calibration_metrics.csv");
 if(!phases||!metrics)throw std::runtime_error("calibration output unavailable");
 phases<<"phase,set,status,completed_batches,valid_intervals,rejected_intervals,covered_ms,measurement_ms,coverage,period_ns,completed_commands,d3d_gpu_ms_including_warmup_and_drain,raw_reports,raw_clock_coverage,raw_clock_large_gaps,first_half_coverage,second_half_coverage\n";
 metrics<<"phase,set,metric,unit,slice,subslice,module,count,weighted_mean,max,per_second_if_count,covered_ms,coverage,signal,first_half_mean,second_half_mean,first_half_count,second_half_count\n";
 phases<<std::setprecision(10);metrics<<std::setprecision(12);
 meta<<"measurement_scope,whole_adapter_synthetic_calibration\n";meta.flush();
 Handle parent;if(o.parent){parent.h=OpenProcess(SYNCHRONIZE,FALSE,o.parent);if(!parent.h)throw std::runtime_error("parent process unavailable");}
 const auto cpuStart=ownCpu100ns();auto ms=[&]{return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-runBegin).count();};
 auto stop=[&]{return InterlockedCompareExchange(&interrupted,0,0)!=0||(parent.h&&WaitForSingleObject(parent.h,0)==WAIT_OBJECT_0)||(!o.stop.empty()&&fs::exists(o.stop))||ms()>=int64_t(zgpu::calibrationDeadlineSeconds)*1000;};
 zgpu::CalibrationWorkload load(gpu);
 meta<<"calibration_schema,3\nfine_timer_active,"<<load.fineTimer()<<"\nd3d_timestamp_queries_available,"<<load.hasGpuTiming()<<"\ngpu_timestamp_hz,"<<timestampHz<<"\n";meta.flush();
 unsigned passed=0,attempted=0;uint64_t totalReports=0;
 for(const auto& phase:zgpu::calibrationPlan){
  if(stop()){phases<<phase.name<<','<<phase.set<<",deadline_or_stop,0,0,0,0,0,0,0\n";continue;}
  auto it=std::find_if(sets.begin(),sets.end(),[&](const Set&s){return s.name==phase.set;});
  if(it==sets.end()){phases<<phase.name<<','<<phase.set<<",set_unavailable,0,0,0,0,0,0,0\n";continue;}
  auto& s=*it;++attempted;
  size_t timeIndex=s.metrics.size(),clockIndex=s.metrics.size();
  for(size_t j=0;j<s.metrics.size();++j){if(s.metrics[j].name=="GpuTime"&&s.metrics[j].unit=="ns")timeIndex=j;if(s.metrics[j].name=="GpuCoreClocks"&&s.metrics[j].unit=="cycles")clockIndex=j;}
  if(timeIndex==s.metrics.size()||clockIndex==s.metrics.size()){phases<<phase.name<<','<<phase.set<<",timebase_unavailable,0,0,0,0,0,0,0\n";continue;}
  std::cout<<"Calibration: "<<phase.name<<" / "<<phase.set<<std::endl;
  load.start(phase.load);
  std::this_thread::sleep_for(std::chrono::milliseconds(zgpu::calibrationWarmupMs));
  uint32_t period=20000000u,buffer=2u*1024u*1024u;
  auto rc=s.group->OpenIoStream(s.set,0,&period,&buffer);
  if(rc!=md::CC_OK){load.finish();phases<<phase.name<<','<<phase.set<<",open_failed,0,0,0,0,0,0,"<<period<<'\n';events<<ms()<<','<<attempted<<",calibration_open_failed,"<<int(rc)<<','<<phase.name<<'\n';continue;}
  Stream stream{s.group};
  if(period<10000u||period>500000000u){auto closed=stream.close();load.finish();phases<<phase.name<<','<<phase.set<<",period_unavailable,0,0,0,0,0,0,"<<period<<'\n';if(closed!=md::CC_OK)throw std::runtime_error("Calibration close failed");continue;}
  const uint32_t cols=uint32_t(s.metrics.size())+s.info;
  std::vector<uint8_t> raw(size_t(zgpu::maxReports)*s.stride);
  std::vector<md::TTypedValue_1_0> vals(size_t(zgpu::maxReports)*cols);
  std::vector<zgpu::CalibrationStat> stat(s.metrics.size()),halfA(s.metrics.size()),halfB(s.metrics.size());
  std::vector<bool> percentUnits;for(const auto&m:s.metrics)percentUnits.push_back(zgpu::percent(m.unit));
  const auto begin=Clock::now(),end=begin+std::chrono::milliseconds(zgpu::calibrationWindowMs);
  bool first=true,ioError=false;uint64_t good=0,bad=0;double covered=0,coveredA=0,coveredB=0;
  zgpu::RawClockCoverage rawClock;const bool rawSupported=s.kblTimeLayout&&timestampHz>=1000000&&timestampHz<=100000000;
  const uint64_t maxRawGap=rawSupported?uint64_t(timestampHz*.1):0;
  while(!stop()&&!load.failed()&&Clock::now()<end){
   uint32_t n=zgpu::maxReports;
   rc=s.group->ReadIoStream(&n,reinterpret_cast<char*>(raw.data()),0);
   if((rc!=md::CC_OK&&rc!=md::CC_READ_PENDING&&rc!=md::CC_TRY_AGAIN)||n>zgpu::maxReports){ioError=true;break;}
   if(!n){std::this_thread::sleep_for(std::chrono::milliseconds(8));continue;}
   if(rawSupported){for(uint32_t row=0;row<n;++row){uint32_t stamp=0;std::memcpy(&stamp,raw.data()+size_t(row)*s.stride+4,sizeof(stamp));rawClock.add(stamp,maxRawGap);}}
   const bool firstHalf=Clock::now()<begin+std::chrono::milliseconds(zgpu::calibrationWindowMs/2);
   uint32_t count=0;rc=s.set->CalculateMetrics(raw.data(),n*s.stride,vals.data(),uint32_t(vals.size()*sizeof(vals[0])),&count,false);
   if(rc!=md::CC_OK||count>n){ioError=true;break;}
   for(uint32_t row=0;row<count;++row){
    if(first){first=false;continue;}
    const auto* v=vals.data()+size_t(row)*cols;const auto ns=value(v[timeIndex]),cycles=value(v[clockIndex]);
    if(!zgpu::validInterval(ns,cycles)||ns>double(period)*2.1){++bad;continue;}
    ++good;covered+=ns;if(firstHalf)coveredA+=ns;else coveredB+=ns;
    for(size_t j=0;j<stat.size();++j){const auto x=value(v[j]);stat[j].add(x,ns,cycles,percentUnits[j]);(firstHalf?halfA[j]:halfB[j]).add(x,ns,cycles,percentUnits[j]);}
   }
   if(n<zgpu::maxReports)std::this_thread::sleep_for(std::chrono::milliseconds(8));
  }
  const double wall=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();
  const auto closed=stream.close();load.finish();
  if(closed!=md::CC_OK)throw std::runtime_error("Calibration stream close failed");
  const auto batches=load.count();const double coverage=wall>0?covered/(wall*1e6):0;
  const double halfWall=zgpu::calibrationWindowMs*.5;
  const double aCoverage=coveredA/(halfWall*1e6),bCoverage=coveredB/(halfWall*1e6);
  const bool enough=wall>=2000&&zgpu::coverageOk(coverage)&&good>=10;
  const bool rawContinuous=rawSupported&&zgpu::coverageOk(rawClock.ns(timestampHz)/(wall*1e6))&&!rawClock.largeGaps;
  // Never substitute raw-clock continuity or D3D timing for missing decoded metric intervals.
  const bool ok=enough&&!ioError&&!load.failed()&&(phase.load==zgpu::Load::Idle||batches>0);
  const char* status=ok?"ok":load.failed()?"workload_failed":ioError?"io_error":rawContinuous?"raw_stream_present_decoded_coverage_low":"insufficient_coverage_or_work";
  if(ok)++passed;totalReports+=good;
  phases<<phase.name<<','<<phase.set<<','<<status<<','<<batches<<','<<good<<','<<bad<<','<<covered/1e6<<','<<wall<<','<<coverage<<','<<period<<','<<load.commandCount()<<',';
  if(load.measuredGpuMs()>=0)phases<<load.measuredGpuMs();phases<<','<<rawClock.reports<<',';
  if(rawSupported)phases<<rawClock.ns(timestampHz)/(wall*1e6);phases<<','<<rawClock.largeGaps<<','<<aCoverage<<','<<bCoverage<<'\n';
  for(size_t j=0;j<stat.size();++j){
   auto& m=s.metrics[j];auto& a=stat[j];if(!a.count)continue;
   metrics<<phase.name<<','<<phase.set<<','<<zgpu::csv(m.name)<<','<<zgpu::csv(m.unit)<<','<<m.slice<<','<<m.ss<<','<<m.module<<','<<a.count<<',';
   if(std::isfinite(a.mean()))metrics<<a.mean();metrics<<','<<a.peak<<',';
   const bool countUnit=m.unit=="bytes"||m.unit=="messages"||m.unit=="pixels"||m.unit=="threads"||m.unit=="texels"||m.unit=="cycles";
   if(countUnit&&std::isfinite(a.rate()))metrics<<a.rate();
   metrics<<','<<double(a.duration)/1e6<<','<<coverage<<','<<zgpu::csv(zgpu::signal(m.name))<<',';
   if(halfA[j].count)metrics<<halfA[j].mean();metrics<<',';if(halfB[j].count)metrics<<halfB[j].mean();metrics<<','<<halfA[j].count<<','<<halfB[j].count<<'\n';
  }
  phases.flush();metrics.flush();events.flush();
  if(!phases||!metrics)throw std::runtime_error("Calibration disk write failed");
  if(load.failed())break;
 }
 meta<<"calibration_phases_passed,"<<passed<<"\ncalibration_phases_planned,"<<zgpu::calibrationPlan.size()<<"\ncalibration_valid_intervals,"<<totalReports<<"\ncollector_elapsed_ms,"<<ms()<<"\ncollector_cpu_ms,"<<(ownCpu100ns()-cpuStart)/10000.0<<"\n";
 meta.flush();return passed==zgpu::calibrationPlan.size()?0:4;
}
int runNvidia(const Opt&o,const zgpu::GpuAdapter&gpu,const std::vector<zgpu::GpuAdapter>&gpus,std::ostream& meta,std::ostream& inventory,std::ostream& samples,std::ostream& windows,std::ostream& events,Clock::time_point begin){
 // NVML does not implement Intel metric sets or PID scoped collection.
 meta<<"source,nvidia_nvml\nmeasurement_scope,whole_adapter\nnvml_semantics,driver_sampling_windows_not_instantaneous\n";
 if(o.pid){meta<<"end_reason,pid_filter_not_supported\n";return 4;}
 if(!o.focus.empty()&&o.focus!="NVML"&&o.focus!="NVIDIA/NVML"){meta<<"end_reason,metric_set_not_supported\n";return 4;}
 zgpu::NvidiaNvml nv;
 try{nv.open(gpu,gpus,meta);}catch(const std::exception&e){meta<<"end_reason,nvml_open_failed\n";events<<"0,0,nvml_open_failed,0,"<<zgpu::csv(e.what())<<'\n';std::cerr<<e.what()<<'\n';return 4;}
 const auto ms=[&]{return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-begin).count();};
 const auto cpuStart=ownCpu100ns();
 Handle parent;if(o.parent){parent.h=OpenProcess(SYNCHRONIZE,FALSE,o.parent);if(!parent.h)throw std::runtime_error("parent process unavailable");}
 const auto stopped=[&]{return InterlockedCompareExchange(&interrupted,0,0)!=0||(parent.h&&WaitForSingleObject(parent.h,0)==WAIT_OBJECT_0)||(!o.stop.empty()&&fs::exists(o.stop));};
 const auto reading=nv.read();
 for(size_t j=0;j<zgpu::nvMetrics.size();++j){const auto&m=zgpu::nvMetrics[j];inventory<<"NVIDIA,NVML,"<<m.name<<','<<m.unit<<",0,-1,-1,"<<m.module<<','<<zgpu::csv(m.signal)<<','<<std::isfinite(reading[j])<<'\n';}
 inventory.flush();if(o.list)return 0;
 const bool haveUtil=std::isfinite(reading[0]);
 meta<<"gpu_utilization_initially_available,"<<haveUtil<<"\n";
 using Stats=std::array<zgpu::NvStat,zgpu::nvMetrics.size()>;
 Stats whole{};uint64_t report=0,usable=0;
 const auto poll=[&](Stats&stat,uint64_t id){
  const auto values=nv.read();const auto time=ms();++report;
  bool any=false;
  for(size_t j=0;j<values.size();++j){const auto&m=zgpu::nvMetrics[j];if(!zgpu::validNvValue(values[j],std::string_view(m.unit)=="percent"))continue;
   stat[j].add(values[j],std::string_view(m.unit)=="percent");whole[j].add(values[j],std::string_view(m.unit)=="percent");any=true;
   samples<<time<<','<<id<<",NVIDIA,NVML,"<<report<<','<<m.name<<','<<values[j]<<','<<m.unit<<",-1,-1,"<<m.module<<'\n';
  }return any;
 };
 const auto waitUntil=[&](Clock::time_point end){while(!stopped()&&Clock::now()<end)std::this_thread::sleep_for(std::chrono::milliseconds(25));};
 const auto flushWindow=[&](const Stats&stat,uint64_t id){
  bool valid=false;
  for(size_t j=0;j<stat.size();++j){const auto&a=stat[j];const auto&m=zgpu::nvMetrics[j];if(!a.count)continue;valid=true;
   windows<<ms()<<','<<id<<",NVIDIA,NVML,"<<m.name<<','<<m.unit<<",-1,-1,"<<m.module<<','<<a.count<<','<<a.mean()<<','<<a.peak<<",n/a,"<<zgpu::csv(m.signal)<<'\n';
  }
  if(stat[0].count)std::cout<<"NVML GPU "<<stat[0].mean()<<" %; memory "<<(stat[1].count?std::to_string(stat[1].mean()):"unavailable")<<" %\n";
  if(valid)++usable;samples.flush();windows.flush();
  if(!samples||!windows)throw std::runtime_error("NVML output failed");
 };
 int result=4;
 if(o.calibration){
  // Eight distinct loads; NVIDIA has no Intel OA groups. Leave a full second
  // for the rolling NVML utilization sample to settle at each transition.
  constexpr std::array<zgpu::Phase,8> plan{{
   {"idle","NVML",zgpu::Load::Idle},{"compute_alu","NVML",zgpu::Load::ComputeAlu},{"pixel_alu","NVML",zgpu::Load::PixelAlu},
   {"texture_hot","NVML",zgpu::Load::TextureHot},{"texture_cold","NVML",zgpu::Load::TextureCold},
   {"memory_read","NVML",zgpu::Load::MemoryRead},{"memory_write","NVML",zgpu::Load::MemoryWrite},{"raster","NVML",zgpu::Load::Raster}
  }};
  std::ofstream phases(o.out/"calibration_phases.csv"),metrics(o.out/"calibration_metrics.csv");
  if(!phases||!metrics)throw std::runtime_error("NVML calibration output unavailable");
  phases<<"phase,set,status,completed_batches,valid_intervals,measurement_ms,completed_commands,d3d_gpu_ms_including_warmup_and_drain,poll_count\n";
  metrics<<"phase,set,metric,unit,slice,subslice,module,count,weighted_mean,max,signal\n";
  phases<<std::setprecision(10);metrics<<std::setprecision(12);
  meta<<"calibration_schema,4\ncalibration_mean_semantics,arithmetic_poll_mean\ncalibration_phases_planned,"<<plan.size()<<'\n';
  zgpu::CalibrationWorkload load(gpu);
  unsigned passed=0;uint64_t id=0;
  const auto deadline=begin+std::chrono::seconds(47);
  for(const auto&phase:plan){
   ++id;if(stopped()||Clock::now()+std::chrono::seconds(4)>deadline||load.failed()){phases<<phase.name<<",NVML,deadline_stop_or_failure,0,0,0,0,,0\n";continue;}
   std::cout<<"NVIDIA calibration: "<<phase.name<<std::endl;
   load.start(phase.load);waitUntil(std::min(deadline,Clock::now()+std::chrono::seconds(1)));
   const auto start=Clock::now(),end=std::min(deadline,start+std::chrono::seconds(3));
   Stats stat{};uint64_t polls=0;
   while(!stopped()&&!load.failed()&&Clock::now()<end){const auto next=Clock::now()+std::chrono::milliseconds(500);poll(stat,id);++polls;waitUntil(std::min(end,next));}
   const double wall=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
   load.finish();
   const bool ok=!load.failed()&&!stopped()&&wall>=2500&&stat[0].count>=4&&(phase.load==zgpu::Load::Idle||load.commandCount()>0);
   if(ok)++passed;
   phases<<phase.name<<",NVML,"<<(ok?"ok":load.failed()?"workload_failed":"insufficient_samples_or_work")<<','<<load.count()<<','<<stat[0].count<<','<<wall<<','<<load.commandCount()<<',';
   if(load.measuredGpuMs()>=0)phases<<load.measuredGpuMs();phases<<','<<polls<<'\n';
   for(size_t j=0;j<stat.size();++j){const auto&a=stat[j];const auto&m=zgpu::nvMetrics[j];if(a.count)metrics<<phase.name<<",NVML,"<<m.name<<','<<m.unit<<",-1,-1,"<<m.module<<','<<a.count<<','<<a.mean()<<','<<a.peak<<','<<zgpu::csv(m.signal)<<'\n';}
   flushWindow(stat,id);phases.flush();metrics.flush();
   if(!phases||!metrics)throw std::runtime_error("NVML calibration disk error");
  }
  meta<<"calibration_phases_passed,"<<passed<<'\n';result=passed==plan.size()?0:4;
 }else{
  const auto deadline=Clock::now()+std::chrono::seconds(o.seconds);
  const auto interval=std::chrono::milliseconds(std::max(o.period,zgpu::nvPollFloorMs));
  const auto length=std::chrono::milliseconds(std::max(o.window,4u*uint32_t(interval.count())));
  meta<<"poll_interval_ms,"<<interval.count()<<"\n";
  uint64_t id=0;
  while(!stopped()&&Clock::now()<deadline){
   Stats stat{};++id;auto end=std::min(deadline,Clock::now()+length);
   while(!stopped()&&Clock::now()<end){auto next=Clock::now()+interval;poll(stat,id);waitUntil(std::min(end,next));}
   flushWindow(stat,id);
   if(samples.tellp()>=std::streamoff(48ull*1024*1024)){events<<ms()<<','<<id<<",local_size_limit,0,\n";break;}
  }
  result=whole[0].count?0:4;
 }
 std::ofstream summary(o.out/"nvml_summary.csv");
 if(!summary)throw std::runtime_error("NVML summary unavailable");
 summary<<"metric,unit,module,count,mean,max,signal\n";summary<<std::setprecision(12);
 for(size_t j=0;j<whole.size();++j){const auto&a=whole[j];const auto&m=zgpu::nvMetrics[j];if(a.count)summary<<m.name<<','<<m.unit<<','<<m.module<<','<<a.count<<','<<a.mean()<<','<<a.peak<<','<<zgpu::csv(m.signal)<<'\n';}
 meta<<"collector_elapsed_ms,"<<ms()<<"\ncollector_cpu_ms,"<<(ownCpu100ns()-cpuStart)/10000.0<<"\npolled_reports,"<<report<<"\nusable_windows,"<<usable<<"\nend_reason,"<<(result==0?"finished_or_stop":"incomplete_or_unavailable")<<"\n";meta.flush();return result;
}
int run(const Opt& o){
 const auto runBegin=Clock::now();
 fs::create_directories(o.out);if(fs::exists(o.out/"session.csv"))throw std::runtime_error("output session already exists");
 std::ofstream meta(o.out/"session.csv"),inventory(o.out/"inventory.csv"),samples(o.out/"samples.csv"),windows(o.out/"windows.csv"),events(o.out/"events.csv");
 if(!meta||!inventory||!samples||!windows||!events)throw std::runtime_error("cannot open output files");
 meta<<"key,value\nschema,1\nrequested_period_ms,"<<o.period<<"\nrequested_window_ms,"<<o.window<<"\nrequested_pid,"<<o.pid<<"\n";
 samples<<"host_read_ms,window_id,group,set,report_id,metric,value,unit,slice,subslice,module\n";
 windows<<"host_end_ms,window_id,group,set,metric,unit,slice,subslice,module,count,mean,max,observed_mean_level,signal\n";
 events<<"host_ms,window_id,event,code,detail\n";samples<<std::setprecision(9);windows<<std::setprecision(12);
 auto gpus=zgpu::detectGpus();zgpu::writeGpuInventory(o.out,gpus);
 if(o.detect)return gpus.empty()?3:0;
 const auto& gpu=zgpu::chooseGpu(gpus,o.gpu,o.requestedVendor);
 meta<<"dxgi_index,"<<gpu.index<<"\nvendor,"<<zgpu::vendorName(gpu.vendor())<<"\nprovider,"<<zgpu::providerName(gpu.vendor())<<"\nmodel,"<<zgpu::csv(zgpu::utf8(gpu.name))<<"\n";
 meta.flush();
 if(!zgpu::providerAvailable(gpu.vendor())){meta<<"end_reason,provider_not_implemented\n";std::cerr<<"GPU detected; hardware counter provider not implemented for "<<zgpu::vendorName(gpu.vendor())<<"\n";return 6;}
 if(gpu.vendor()==zgpu::Vendor::Nvidia)return runNvidia(o,gpu,gpus,meta,inventory,samples,windows,events,runBegin);
 meta<<"source,Intel MDAPI\n";
 Device d;d.open(o.adapter,gpu);auto p=d.dev->GetParams();
 meta<<"adapter,"<<zgpu::csv(d.name)<<"\ndevice_id,"<<d.deviceId<<"\nlegacy_default_adapter,"<<d.legacy<<"\napi,"<<p->Version.MajorNumber<<'.'<<p->Version.MinorNumber<<'.'<<p->Version.BuildNumber<<"\n";
 for(const char* key:{"EuCoresTotalCount","EuSlicesTotalCount","EuSubslicesTotalCount","SamplersTotalCount","PciDeviceId"}){if(auto v=d.dev->GetGlobalSymbolValueByName(key)){meta<<key<<',';printValue(meta,*v);meta<<'\n';}}
 meta.flush();auto sets=enumerate(d,inventory);inventory.flush();
 std::cout<<"MDAPI stream sets: "<<sets.size()<<"\n";
 if(o.list)return sets.empty()?3:0;
 if(o.calibration){if(d.legacy&&std::count_if(gpus.begin(),gpus.end(),[&](const zgpu::GpuAdapter& x){return x.vendorId==gpu.vendorId&&x.deviceId==gpu.deviceId;})!=1)throw std::runtime_error("Ambiguous legacy GPU");double hz=0;if(auto t=d.dev->GetGlobalSymbolValueByName("GpuTimestampFrequency"))hz=value(*t);return runCalibration(o,gpu,sets,meta,events,runBegin,hz);}
 if(!o.focus.empty())sets.erase(std::remove_if(sets.begin(),sets.end(),[&](const Set&s){return s.name!=o.focus&&s.groupName+"/"+s.name!=o.focus;}),sets.end());
 // Greedy coverage: prioritize new physical-module metrics, avoid cycling
 // dozens of near-identical sets; inventory still records every exposed set.
 if(o.focus.empty()&&sets.size()>o.sets){
  std::set<std::string> seen;std::vector<Set> picked;
  while(picked.size()<o.sets&&!sets.empty()){
   auto score=[&](const Set& s){uint64_t n=0;for(auto&m:s.metrics)if(!seen.count(m.name))n+=m.ss>=0?30:m.module!="other"?3:1;return n;};
   auto best=std::max_element(sets.begin(),sets.end(),[&](const Set&a,const Set&b){return score(a)<score(b);});
   if(!score(*best)&&!picked.empty())break;
   for(auto&m:best->metrics)seen.insert(m.name);picked.push_back(std::move(*best));sets.erase(best);
  }sets=std::move(picked);
 }
 if(sets.empty())throw std::runtime_error("no exposed periodic hardware metric set matching request");
 meta<<"selected_sets,"<<sets.size()<<"\nmeasurement_scope,"<<(o.pid?"driver_pid_filter_requested":"whole_adapter")<<"\n";
 for(auto&s:sets)meta<<"selected_set,"<<zgpu::csv(s.groupName+"/"+s.name)<<'\n';meta.flush();
 Handle parent;if(o.parent){parent.h=OpenProcess(SYNCHRONIZE,FALSE,o.parent);if(!parent.h)throw std::runtime_error("parent process unavailable");}
 const auto cpuStart=ownCpu100ns();auto start=Clock::now();auto ms=[&]{return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-start).count();};
 auto stop=[&]{return InterlockedCompareExchange(&interrupted,0,0)!=0||(parent.h&&WaitForSingleObject(parent.h,0)==WAIT_OBJECT_0)||(!o.stop.empty()&&fs::exists(o.stop))||ms()>=int64_t(o.seconds)*1000;};
 std::ofstream weighted(o.out/"weighted_metrics.csv");
 if(!weighted)throw std::runtime_error("weighted metric output unavailable");
 weighted<<"scope,window_id,group,set,metric,unit,slice,subslice,time_count,time_ns,time_weighted_mean,cycle_count,gpu_clocks,cycle_weighted_mean\n";
 weighted<<std::setprecision(12);
 std::vector<std::vector<zgpu::RatioWeights>> whole(sets.size());
 for(size_t si=0;si<sets.size();++si)whole[si].resize(sets[si].metrics.size());
 auto emitWeighted=[&](const char* scope,uint64_t window,const Set& s,const std::vector<zgpu::RatioWeights>& values){
    for(size_t j=0;j<values.size();++j){
        const auto& m=s.metrics[j];const auto& a=values[j];
        if(!a.time.valid()&&!a.cycles.valid())continue;
        weighted<<scope<<','<<window<<','<<zgpu::csv(s.groupName)<<','<<zgpu::csv(s.name)<<','<<zgpu::csv(m.name)<<','<<zgpu::csv(m.unit)<<','<<m.slice<<','<<m.ss<<','
            <<a.time.count<<','<<a.time.weight<<',';
        if(a.time.valid())weighted<<a.time.mean();
        weighted<<','<<a.cycles.count<<','<<a.cycles.weight<<',';
        if(a.cycles.valid())weighted<<a.cycles.mean();
        weighted<<'\n';
    }
 };
 uint64_t id=0,decoded=0;unsigned usable=0;bool limit=false;std::vector<bool> rejected(sets.size());std::vector<unsigned> emptyWindows(sets.size());
 while(!stop()&&!limit){
  bool opened=false;
  for(size_t si=0;si<sets.size()&&!stop()&&!limit;++si){
   if(rejected[si])continue;auto& s=sets[si];++id;uint32_t period=o.period*1000000u,buffer=2u*1024u*1024u;
   auto rc=s.group->OpenIoStream(s.set,o.pid,&period,&buffer);
   if(rc!=md::CC_OK){events<<ms()<<','<<id<<",open_failed,"<<int(rc)<<','<<zgpu::csv(s.name)<<'\n';rejected[si]=true;continue;}
   Stream stream{s.group};opened=true;
   events<<ms()<<','<<id<<",open,0,"<<zgpu::csv(s.name+" period_ns="+std::to_string(period)+" buffer="+std::to_string(buffer))<<'\n';
   if(period<10000u||period>1000000000u){events<<ms()<<','<<id<<",unsupported_negotiated_period,0,\n";rejected[si]=true;continue;}
   const auto poll=std::chrono::milliseconds(std::clamp(period/1000000u*8u,1u,100u));
   const uint32_t cols=uint32_t(s.metrics.size())+s.info;
   std::vector<uint8_t> raw(size_t(zgpu::maxReports)*s.stride);
   std::vector<md::TTypedValue_1_0> vals(size_t(zgpu::maxReports)*cols);
   std::vector<zgpu::Mean> stats(s.metrics.size());
   std::vector<zgpu::RatioWeights> weightedWindow(s.metrics.size());
   size_t timeIndex=s.metrics.size(),clockIndex=s.metrics.size();
   std::vector<bool> ratio(s.metrics.size());
   for(size_t j=0;j<s.metrics.size();++j){
       const auto& m=s.metrics[j];
       if(m.name=="GpuTime"&&m.unit=="ns")timeIndex=j;
       if(m.name=="GpuCoreClocks"&&m.unit=="cycles")clockIndex=j;
       ratio[j]=zgpu::percent(m.unit)||m.unit=="MHz";
   }
   std::vector<std::string> metricNames,suffixes;metricNames.reserve(s.metrics.size());suffixes.reserve(s.metrics.size());
   for(const auto&m:s.metrics){metricNames.push_back(zgpu::csv(m.name)+",");suffixes.push_back(","+zgpu::csv(m.unit)+","+std::to_string(m.slice)+","+std::to_string(m.ss)+","+m.module+"\n");}
   const auto groupPrefix=","+std::to_string(id)+","+zgpu::csv(s.groupName)+","+zgpu::csv(s.name)+",";
   const auto actualWindow=std::max<uint32_t>(o.window,4u*((period+999999u)/1000000u));
   auto end=Clock::now()+std::chrono::milliseconds(actualWindow);
   bool first=true;uint64_t nDecoded=0;unsigned drain=0;
   while(!stop()&&Clock::now()<end&&!limit){
    // Poll in bounded batches; avoids driver-specific blocking WaitForReports
    // and limits shutdown latency while the driver itself remains responsive.
    if(!drain)std::this_thread::sleep_for(poll);
    else if(drain>=4){std::this_thread::sleep_for(std::chrono::milliseconds(1));drain=0;}
    uint32_t n=zgpu::maxReports;
    rc=s.group->ReadIoStream(&n,reinterpret_cast<char*>(raw.data()),0);
    if((rc!=md::CC_OK&&rc!=md::CC_READ_PENDING&&rc!=md::CC_TRY_AGAIN)||n>zgpu::maxReports){events<<ms()<<','<<id<<",read_failed,"<<int(rc)<<",\n";rejected[si]=true;break;}
    if(!n){drain=0;continue;}
    if(n==zgpu::maxReports){++drain;events<<ms()<<','<<id<<",full_batch_possible_backlog,0,\n";}else drain=0;
    uint32_t count=0;rc=s.set->CalculateMetrics(raw.data(),n*s.stride,vals.data(),uint32_t(vals.size()*sizeof(vals[0])),&count,false);
    if(rc!=md::CC_OK||count>n){events<<ms()<<','<<id<<",decode_failed,"<<int(rc)<<",\n";rejected[si]=true;break;}
    const auto now=ms();
    for(uint32_t row=0;row<count;++row){
     // Avoid cross-window/stream startup deltas; the driver retains a previous report.
     if(first){first=false;continue;}
     bool valid=false;
     for(size_t j=0;j<s.metrics.size();++j)if(std::isfinite(value(vals[size_t(row)*cols+j]))){valid=true;break;}
     if(!valid){events<<now<<','<<id<<",no_numeric_metrics,0,\n";continue;}
     ++decoded;++nDecoded;
     const auto prefix=std::to_string(now)+groupPrefix+std::to_string(decoded)+",";
     const double ns=timeIndex<s.metrics.size()?value(vals[size_t(row)*cols+timeIndex]):0.;
     const double clocks=clockIndex<s.metrics.size()?value(vals[size_t(row)*cols+clockIndex]):0.;
     for(size_t j=0;j<s.metrics.size();++j){const auto& v=vals[size_t(row)*cols+j];double x=value(v);if(!std::isfinite(x))continue;
      stats[j].add(x);
      if(ratio[j]){weightedWindow[j].add(x,ns,clocks);whole[si][j].add(x,ns,clocks);}
      samples<<prefix<<metricNames[j];printValue(samples,v);samples<<suffixes[j];
     }
     if(!samples||samples.tellp()>=std::streamoff(48ull*1024*1024)){limit=true;events<<ms()<<','<<id<<",local_size_limit,0,\n";break;}
    }
   }
   auto closed=stream.close();
   if(closed!=md::CC_OK){events<<ms()<<','<<id<<",close_failed,"<<int(closed)<<",\n";throw std::runtime_error("MDAPI stream close failed");}
   if(nDecoded){++usable;emptyWindows[si]=0;}
   else if(++emptyWindows[si]>=2){events<<ms()<<','<<id<<",no_data_set_disabled,0,\n";rejected[si]=true;}
   const auto now=ms();std::cout<<"\n["<<s.name<<"] "<<nDecoded<<" reports; other metric sets not simultaneous\n";
   std::map<std::pair<int,int>,std::vector<size_t>> display;
   for(size_t j=0;j<s.metrics.size();++j){auto& m=s.metrics[j];auto& a=stats[j];if(!a.n)continue;
    auto mean=a.mean();windows<<now<<','<<id<<','<<zgpu::csv(s.groupName)<<','<<zgpu::csv(s.name)<<','<<zgpu::csv(m.name)<<','<<zgpu::csv(m.unit)<<','<<m.slice<<','<<m.ss<<','<<m.module<<','<<a.n<<','<<mean<<','<<a.maximum<<','<<zgpu::level(mean,m.unit)<<','<<zgpu::csv(zgpu::signal(m.name))<<'\n';
    if(m.ss>=0||(m.module!="other"&&zgpu::percent(m.unit)))display[{m.slice,m.ss}].push_back(j);
   }
   for(auto& entry:display){auto [slice,ss]=entry.first;
    std::cout<<(ss>=0?"Slice"+(slice>=0?std::to_string(slice):"?")+"/SS"+std::to_string(ss):"Global / aggregate")<<"\n";
    for(size_t j:entry.second){const auto& metric=s.metrics[j];double v=stats[j].mean();
     std::cout<<"  "<<metric.module<<" | "<<metric.name<<" : "<<std::fixed<<std::setprecision(1)<<v<<" "<<metric.unit<<" ["<<zgpu::level(v,metric.unit)<<"; "<<zgpu::signal(metric.name)<<"]\n";
    }
   }
   emitWeighted("window",id,s,weightedWindow);weighted.flush();
   std::cout.flush();samples.flush();windows.flush();events.flush();if(!samples||!windows||!events||!weighted)throw std::runtime_error("disk write failure");
  }
  if(!opened)break;
 }
 for(size_t si=0;si<sets.size();++si)emitWeighted("session",0,sets[si],whole[si]);
 weighted.flush();if(!weighted)throw std::runtime_error("weighted summary write failure");
 const auto cpuEnd=ownCpu100ns();meta<<"collector_cpu_ms,"<<(cpuEnd>=cpuStart?(cpuEnd-cpuStart)/10000.0:0)<<"\ncollector_elapsed_ms,"<<ms()<<"\n";
 meta<<"decoded_reports,"<<decoded<<"\nusable_windows,"<<usable<<"\nend_reason,"<<(limit?"size_limit":stop()?"stop_or_timeout":"all_streams_unavailable")<<"\n";
 meta.flush();return decoded?0:4;
}
int wmain(int argc,wchar_t** argv){SetConsoleCtrlHandler(ctrl,TRUE);try{
 auto o=parse(argc,argv);
 if(o.shaderCheck){zgpu::checkWorkloadShaders();std::cout<<"8 HLSL entry points compiled\n";return 0;}
 if(o.workloadSmoke){zgpu::CalibrationWorkload w(zgpu::GpuAdapter{},true);for(auto mode:{zgpu::Load::ComputeAlu,zgpu::Load::PixelAlu,zgpu::Load::TextureHot,zgpu::Load::TextureCold,zgpu::Load::MemoryRead,zgpu::Load::MemoryWrite,zgpu::Load::Raster}){w.start(mode);auto deadline=Clock::now()+std::chrono::seconds(3);while(!w.count()&&!w.failed()&&Clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(10));w.finish();if(!w.count()||w.failed()||w.commandCount()!=w.count()*zgpu::commandsPerBatch(mode,true))throw std::runtime_error("Software workload smoke failed");}std::cout<<"7 D3D11 software workloads completed (not hardware metrics)\n";return 0;}
 return run(o);
 }catch(const std::exception& e){std::cerr<<"Z GPU Analyzer: "<<e.what()<<'\n';return 2;}}
