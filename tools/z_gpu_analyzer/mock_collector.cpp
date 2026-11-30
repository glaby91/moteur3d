// CI-only synthetic fixture. Never shipped as the analyzer.
#include <filesystem>
#include <fstream>
#include <string>
#include <chrono>
#include <thread>
namespace fs=std::filesystem;
int wmain(int argc,wchar_t**argv){
 fs::path out,stop;bool calibration=false,detect=false;for(int i=1;i<argc;++i){std::wstring a=argv[i];if(a==L"--calibrate"){calibration=true;continue;}if(a==L"--detect"){detect=true;continue;}if(i+1>=argc)break;if(a==L"--out")out=argv[i+1];else if(a==L"--stop-file")stop=argv[i+1];++i;}
 if(out.empty()||stop.empty())return 2;
 fs::create_directories(out);
 std::ofstream(out/"inventory.csv")<<"group,set,metric,unit,hw_unit,slice,subslice,module,description,stream_eligible\nOA,Fixture,Sampler00InputAvailable,percent,2,0,0,sampler,Synthetic fixture only,1\n";
 std::ofstream(out/"session.csv")<<"key,value\nsource,CI synthetic fixture (not hardware)\ndecoded_reports,1\n";
 std::ofstream(out/"samples.csv")<<"host_read_ms,window_id,group,set,report_id,metric,value,unit,slice,subslice,module\n100,1,OA,Fixture,1,Sampler00InputAvailable,80,percent,0,0,sampler\n";
 std::ofstream(out/"windows.csv")<<"host_end_ms,window_id,group,set,metric,unit,slice,subslice,module,count,mean,max,observed_mean_level,signal\n2000,1,OA,Fixture,Sampler00InputAvailable,percent,0,0,sampler,1,80,80,elevated,availability\n";
 std::ofstream(out/"events.csv")<<"host_ms,window_id,event,code,detail\n0,1,synthetic,0,CI only\n";
 if(calibration||detect){
  std::ofstream(out/"gpu_inventory.csv")<<"dxgi_index,vendor,model,vendor_id,device_id,subsystem_id,revision,dedicated_bytes,shared_bytes,provider,provider_implemented\n0,Intel,CI Fixture,32902,22806,0,0,0,0,intel_mdapi,1\n";
  if(calibration){
   std::ofstream(out/"calibration_phases.csv")<<"phase,set,status,completed_batches,valid_intervals,rejected_intervals,covered_ms,measurement_ms,coverage,period_ns\ncompute_alu,ComputeExtended,ok,5,50,0,2500,2500,1,20000000\n";
   std::ofstream(out/"calibration_metrics.csv")<<"phase,set,metric,unit,slice,subslice,module,count,weighted_mean,max,per_second_if_count,covered_ms,coverage,signal\ncompute_alu,ComputeExtended,EuActive,percent,-1,-1,execution,50,80,85,,2500,1,activity\n";
  }
  return 0;
 }
 auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(20);
 while(!fs::exists(stop)&&std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(20));
 return fs::exists(stop)?0:4;
}
