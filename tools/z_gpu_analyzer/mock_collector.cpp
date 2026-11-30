// CI-only synthetic fixture. Never shipped as the analyzer.
#include <filesystem>
#include <fstream>
#include <string>
#include <chrono>
#include <thread>
namespace fs=std::filesystem;
int wmain(int argc,wchar_t**argv){
 fs::path out,stop;for(int i=1;i+1<argc;i+=2){std::wstring a=argv[i];if(a==L"--out")out=argv[i+1];else if(a==L"--stop-file")stop=argv[i+1];}
 if(out.empty()||stop.empty())return 2;
 fs::create_directories(out);
 std::ofstream(out/"inventory.csv")<<"group,set,metric,unit,hw_unit,slice,subslice,module,description,stream_eligible\nOA,Fixture,Sampler00InputAvailable,percent,2,0,0,sampler,Synthetic fixture only,1\n";
 std::ofstream(out/"session.csv")<<"key,value\nsource,CI synthetic fixture (not hardware)\ndecoded_reports,1\n";
 std::ofstream(out/"samples.csv")<<"host_read_ms,window_id,group,set,report_id,metric,value,unit,slice,subslice,module\n100,1,OA,Fixture,1,Sampler00InputAvailable,80,percent,0,0,sampler\n";
 std::ofstream(out/"windows.csv")<<"host_end_ms,window_id,group,set,metric,unit,slice,subslice,module,count,mean,max,observed_mean_level,signal\n2000,1,OA,Fixture,Sampler00InputAvailable,percent,0,0,sampler,1,80,80,elevated,availability\n";
 std::ofstream(out/"events.csv")<<"host_ms,window_id,event,code,detail\n0,1,synthetic,0,CI only\n";
 auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(20);
 while(!fs::exists(stop)&&std::chrono::steady_clock::now()<deadline)std::this_thread::sleep_for(std::chrono::milliseconds(20));
 return fs::exists(stop)?0:4;
}
