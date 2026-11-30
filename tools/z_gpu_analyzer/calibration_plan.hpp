#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
namespace zgpu {
enum class Load { Idle, ComputeAlu, PixelAlu, TextureHot, TextureCold, MemoryRead, MemoryWrite, Raster };
struct Phase { const char* name; const char* set; Load load; };
inline constexpr std::array<Phase,13> calibrationPlan{{
 {"idle","RenderBasic",Load::Idle},
 {"compute_alu","ComputeExtended",Load::ComputeAlu},
 {"pixel_alu","RenderBasic",Load::PixelAlu},
 {"texture_hot","Sampler",Load::TextureHot},
 {"texture_cold","Sampler",Load::TextureCold},
 {"texture_cold_render","RenderBasic",Load::TextureCold},
 {"memory_read","MemoryReads",Load::MemoryRead},
 {"memory_cache","ComputeL3Cache",Load::MemoryRead},
 {"memory_l3_banks","L3_1",Load::MemoryRead},
 {"memory_write","MemoryWrites",Load::MemoryWrite},
 {"raster_backend","RasterizerAndPixelBackend",Load::Raster},
 {"raster_dispatch","TDL_1",Load::Raster},
 {"raster_pipeline","RenderPipeProfile",Load::Raster}
}};
inline constexpr uint32_t calibrationWindowMs=2500,calibrationWarmupMs=180,calibrationDeadlineSeconds=47;
// Bound work between fences. Pixel ALU was the longest operation in 002.
constexpr unsigned commandsPerBatch(Load load,bool smoke){return smoke?1u:load==Load::Idle?0u:load==Load::PixelAlu?2u:4u;}
struct RawClockCoverage {
 uint32_t previous=0;bool seen=false;uint64_t ticks=0,largeGaps=0,reports=0;
 void add(uint32_t timestamp,uint64_t maxGap){++reports;if(seen){const uint32_t delta=timestamp-previous;if(delta<=maxGap)ticks+=delta;else ++largeGaps;}previous=timestamp;seen=true;}
 double ns(double hz)const{return hz>0?double(ticks)*1e9/hz:0;}
};
inline bool coverageOk(double fraction){return std::isfinite(fraction)&&fraction>=.65&&fraction<=1.15;}
static_assert(calibrationPlan.size()*(calibrationWindowMs+calibrationWarmupMs)<calibrationDeadlineSeconds*1000u);
inline bool validInterval(double ns,double clocks){
 return std::isfinite(ns)&&std::isfinite(clocks)&&ns>0&&ns<=1000000000.0&&clocks>=0&&clocks<=4000000000.0&&clocks<=4*ns+10000;
}
struct CalibrationStat{
 long double weighted=0,weight=0,total=0,duration=0;
 uint64_t count=0;double peak=-std::numeric_limits<double>::infinity();
 void add(double v,double ns,double cycles,bool pct){
  if(!std::isfinite(v)||v<0||(pct&&v>100)||!validInterval(ns,cycles))return;
  const double w=pct?cycles:ns;
  if(w<=0)return;
  ++count;weighted+=static_cast<long double>(v)*w;weight+=w;total+=v;duration+=ns;if(v>peak)peak=v;
 }
 double mean()const{return weight?double(weighted/weight):std::numeric_limits<double>::quiet_NaN();}
 double rate()const{return duration?double(total*1000000000.L/duration):std::numeric_limits<double>::quiet_NaN();}
};
}
