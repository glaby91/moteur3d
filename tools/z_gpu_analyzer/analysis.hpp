#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>
namespace zgpu {
inline constexpr uint32_t maxMetrics=2048,maxReports=128,maxSets=128,maxRawBytes=4096;
inline std::string lower(std::string s){for(char& c:s)if(c>='A'&&c<='Z')c=char(c+32);return s;}
inline bool has(const std::string& s,const char* q){return s.find(q)!=std::string::npos;}
inline std::string csv(const std::string& s){std::string r="\"";for(char c:s){if(c=='"')r+='"';r+=c;}return r+'"';}
inline int subslice(const std::string& s){
 const auto n=lower(s);
 for(const std::string key:{"subslice","sub_slice","ss"}){
  size_t p=0;while((p=n.find(key,p))!=std::string::npos){
   size_t e=p+key.size();p=e;
   while(e<n.size()&&(n[e]=='_'||n[e]==' '||n[e]=='['))++e;
   if(e<n.size()&&n[e]>='0'&&n[e]<='9'){
    unsigned v=0;while(e<n.size()&&n[e]>='0'&&n[e]<='9'){v=v*10+unsigned(n[e++]-'0');if(v>63)return -1;}
    return int(v);
   }
  }
 }
 return -1;
}
inline std::string module(const std::string& name){
 auto n=lower(name);
 if(has(n,"sampler"))return "sampler";
 if(has(n,"dispatcher")||has(n,"dispatch")||has(n,"threadstall"))return "dispatcher";
 if(has(n,"l3")||has(n,"cache"))return "cache";
 if(has(n,"bandwidth")||has(n,"memory")||has(n,"dram"))return "memory";
 if(has(n,"raster")||has(n,"pixelbackend")||has(n,"depth")||has(n,"ztest"))return "raster";
 if(has(n,"eu")||has(n,"alu")||has(n,"fpu"))return "execution";
 return "other";
}
// Only report an observed percentage, not a diagnosis of physical saturation.
inline bool percent(const std::string& u){auto s=lower(u);return s=="%"||s=="percent"||s=="percentage";}
inline const char* level(double x,const std::string& unit){
 if(!std::isfinite(x)||!percent(unit)||x<0||x>100)return "n/a";
 return x>=90?"high":x>=70?"elevated":"below70";
}
struct Mean{uint64_t n=0;long double sum=0;double maximum=-std::numeric_limits<double>::infinity();
 void add(double v){if(std::isfinite(v)){++n;sum+=v;maximum=std::max(maximum,v);}}
 double mean()const{return n?double(sum/n):std::numeric_limits<double>::quiet_NaN();}
};
inline bool validShape(uint32_t m,uint32_t info,uint32_t bytes){
 return m&&m<=maxMetrics&&info<=maxMetrics-m&&bytes&&bytes<=maxRawBytes;
}
}
