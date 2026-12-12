#include "runtime003_core.h"

int main(int argc,char** argv){
    using namespace nru003;
    try{
        require(argc==1||argc==3,"usage: nru_runtime003 [model.nrp preview.pgm]");
        Model model=synthetic();
        if(argc==3){std::ifstream in(argv[1],std::ios::binary);model=load(in);}
        for(int i=0;i<4;++i)verifyDisk(buildTable(i),i);
        const auto table=buildTable(model.radius);
        const auto identity=prepare({{{16384,0,0},{0,16384,0},{0,0,16384}}},model.grid);
        const auto turned=prepare({{{11585,0,-11585},{0,16384,0},{11585,0,11585}}},model.grid);
        Frame f;f.render(model,identity,table);
        const auto ref=f.checksum();f.render(model,identity,table);
        require(ref==f.checksum(),"non-deterministic output");
        Model reversed=model;std::reverse(reversed.q.begin(),reversed.q.end());
        f.render(reversed,identity,table);require(ref==f.checksum(),"order-dependent visibility");
        if(argc==1){
            require(f.alpha[(Side/2)*Side+Side/2]==255,"cube center uncovered");
            require(f.depth[(Side/2)*Side+Side/2]>32768,"nearest depth incorrect");
            require(f.alpha[0]==0&&f.depth[0]==0,"background invalid");
        }
        if(argc==3)save(f,argv[2]);
        // Hash every output frame, preventing dead-code elimination; timing includes the hash.
        constexpr int Iterations=400;
        uint64_t guard=0,stamps=0,writes=0;
        auto t=std::chrono::steady_clock::now();
        for(int i=0;i<Iterations;++i){f.render(model,(i&1)?identity:turned,table);
            guard=(guard<<1)^f.checksum();stamps+=f.stamps;writes+=f.writes;}
        const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-t).count()/Iterations;
        std::cout<<"NRU003 fixed-point kernel OK; points="<<model.q.size()
                 <<"; bytes="<<model.q.size()*sizeof(Point)
                 <<"; ms/frame including checksum="<<ms
                 <<"; stamps/frame="<<stamps/Iterations<<"; depth writes/frame="<<writes/Iterations
                 <<"; checksum="<<ref<<"; benchmark guard="<<guard<<"\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
