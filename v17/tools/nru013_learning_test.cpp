#include "../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_nru_learning013.h"
#include <cassert>
#include <array>
int main(){
    using namespace m3d::nru013;
    using V=std::array<uint32_t,11>;
    std::vector<V> src;
    for(unsigned i=0;i<30000;++i){V v{};v[0]=i%12;v[1]=i%3;src.push_back(v);}
    auto p=learn(src);
    m3d::static_geometry::PreparedMesh<V> out;
    if(!reconstruct(src,p,out)||p.unique>=src.size()/10)return 1;
    for(size_t i=0;i<src.size();++i)if(out.vertices[p.indices[i]]!=src[i])return 2;
    auto bad=p;bad.indices[1]=bad.indices[0];if(reconstruct(src,bad,out))return 3;
    auto path=fs::temp_directory_path()/("nru013-test-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())+".nri3");
    auto h=fingerprint(src.data(),src.size()*sizeof(V));save(path,src.size(),sizeof(V),h,p);
    Pattern q;if(!load(path,src.size(),sizeof(V),h,q)||q.indices!=p.indices||!reconstruct(src,q,out))return 4;
    if(load(path,src.size(),sizeof(V),h+1,q))return 5;
    std::error_code ec;fs::remove(path,ec);
    std::vector<V> unique=src;for(size_t i=0;i<unique.size();++i)unique[i][0]=uint32_t(i);
    if(learn(unique).unique!=unique.size())return 6;
    std::cout<<"NRU013 exact vertex round-trip: "<<src.size()<<" samples, "<<p.unique<<" unique; bad mapping rejected; persistence verified\n";
}
