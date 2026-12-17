#pragma once
// Z-RASTER-PROFILE-001: opt-in, synchronous diagnostic only.
// No render state changes; D3D11 pipeline statistics are not EU stall counters.
class ZRasterProfile001 {
    using Clock=std::chrono::steady_clock;
    struct Stage {
        const char* name=nullptr;
        ComPtr<ID3D11Query> begin,end,stats;
        Clock::time_point cpu;
        double submitMs=0;
    };
    ID3D11Device* d_=nullptr;
    ID3D11DeviceContext* c_=nullptr;
    ComPtr<ID3D11Query> disjoint_,event_;
    std::array<Stage,64> stages_{};
    size_t count_=0;
    bool opened_=false,active_=false,valid_=true;
    int w_,h_;
    bool native_;
    const char* path_=nullptr;
    bool query(D3D11_QUERY kind,ComPtr<ID3D11Query>& q){
        D3D11_QUERY_DESC desc{};desc.Query=kind;
        return SUCCEEDED(d_->CreateQuery(&desc,q.GetAddressOf()));
    }
    void close(){
        if(!active_)return;
        auto& s=stages_[count_-1];
        s.submitMs=std::chrono::duration<double,std::milli>(Clock::now()-s.cpu).count();
        c_->End(s.stats.Get());c_->End(s.end.Get());active_=false;
    }
public:
    ZRasterProfile001(ID3D11Device* d,ID3D11DeviceContext* c,int w,int h,bool native)
      :w_(w),h_(h),native_(native){
        const char* opt=std::getenv("CSE_WARP_ZRASTER_PROFILE_001");
        if(!opt||std::strcmp(opt,"1")!=0)return;
        d_=d;c_=c;path_=std::getenv("CSE_WARP_ZRASTER_CSV");
        if(!query(D3D11_QUERY_TIMESTAMP_DISJOINT,disjoint_)||!query(D3D11_QUERY_EVENT,event_))return;
        c_->Begin(disjoint_.Get());opened_=true;
    }
    void mark(const char* name){
        if(!opened_)return;
        close();
        if(count_==stages_.size()){valid_=false;return;}
        auto& s=stages_[count_];s.name=name;
        if(!query(D3D11_QUERY_TIMESTAMP,s.begin)||!query(D3D11_QUERY_TIMESTAMP,s.end)||
           !query(D3D11_QUERY_PIPELINE_STATISTICS,s.stats)){valid_=false;return;}
        ++count_;c_->End(s.begin.Get());c_->Begin(s.stats.Get());
        s.cpu=Clock::now();active_=true;
    }
    void finish(){
        if(!opened_)return;
        close();c_->End(disjoint_.Get());opened_=false;
        c_->End(event_.Get());c_->Flush();
        const auto start=Clock::now();BOOL ready=FALSE;HRESULT hr=S_FALSE;
        while((hr=c_->GetData(event_.Get(),&ready,sizeof(ready),D3D11_ASYNC_GETDATA_DONOTFLUSH))==S_FALSE){
            if(Clock::now()-start>std::chrono::seconds(10))break;
            Sleep(1);
        }
        const double wait=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT info{};
        if(!valid_||hr!=S_OK||!ready||c_->GetData(disjoint_.Get(),&info,sizeof(info),D3D11_ASYNC_GETDATA_DONOTFLUSH)!=S_OK||info.Disjoint||!info.Frequency){
            std::fprintf(stderr,"ZRASTER001 invalid frame\n");return;
        }
        std::array<UINT64,64> begin{},end{};
        std::array<D3D11_QUERY_DATA_PIPELINE_STATISTICS,64> stats{};
        for(size_t i=0;i<count_;++i){
            auto& s=stages_[i];
            if(c_->GetData(s.begin.Get(),&begin[i],sizeof(UINT64),D3D11_ASYNC_GETDATA_DONOTFLUSH)!=S_OK||
               c_->GetData(s.end.Get(),&end[i],sizeof(UINT64),D3D11_ASYNC_GETDATA_DONOTFLUSH)!=S_OK||
               c_->GetData(s.stats.Get(),&stats[i],sizeof(stats[i]),D3D11_ASYNC_GETDATA_DONOTFLUSH)!=S_OK||end[i]<begin[i]){
                std::fprintf(stderr,"ZRASTER001 unavailable stage\n");return;
            }
        }
        static std::atomic<unsigned long long> seq{0};const auto frame=++seq;
        FILE* out=path_&&*path_?std::fopen(path_,"a"):stderr;
        if(!out){std::fprintf(stderr,"ZRASTER001 cannot open CSV\n");return;}
        if(out!=stderr&&std::ftell(out)==0)std::fprintf(out,"frame,stage,width,height,native,gpu_ms,cpu_submit_ms,ia_vertices,ia_primitives,vs_invocations,clip_primitives,ps_invocations,cs_invocations,frame_wait_ms\n");
        for(size_t i=0;i<count_;++i){
            const auto& q=stats[i];const double ms=1000.*double(end[i]-begin[i])/double(info.Frequency);
            std::fprintf(out,"%llu,%s,%d,%d,%d,%.6f,%.6f,%llu,%llu,%llu,%llu,%llu,%llu,%.6f\n",
                frame,stages_[i].name,w_,h_,int(native_),ms,stages_[i].submitMs,
                (unsigned long long)q.IAVertices,(unsigned long long)q.IAPrimitives,
                (unsigned long long)q.VSInvocations,(unsigned long long)q.CPrimitives,
                (unsigned long long)q.PSInvocations,(unsigned long long)q.CSInvocations,wait);
        }
        if(out!=stderr)std::fclose(out);else std::fflush(out);
    }
    ~ZRasterProfile001(){if(opened_){close();c_->End(disjoint_.Get());}}
};
