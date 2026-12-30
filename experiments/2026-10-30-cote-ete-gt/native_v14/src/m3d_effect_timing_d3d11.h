#pragma once
// Nonblocking timestamp queries. Results refer to the most recent completed
// frame and may be several frames old. Disabled outside profiling.
#include <d3d11.h>
#include <wrl/client.h>
#include <array>
#include <cstdint>

namespace m3d::effect_timing {
enum class Stage : unsigned { Reflections, Ao, Bloom, Composite, AoComposite, Count };
constexpr unsigned stageCount=unsigned(Stage::Count);
struct Sample {
 bool valid=false;
 uint64_t frame=0;
 unsigned mask=0;
 std::array<double,stageCount> ms{};
};
class Timer {
 using Query=Microsoft::WRL::ComPtr<ID3D11Query>;
 struct Slot {
  Query disjoint,begin[stageCount],end[stageCount];
  bool pending=false;
  unsigned mask=0;
  uint64_t frame=0;
 };
 std::array<Slot,4> slots_{};
 ID3D11Device* device_=nullptr;
 ID3D11DeviceContext* context_=nullptr;
 Slot* active_=nullptr;
 uint64_t frame_=0;
 Sample sample_{};
 bool initialize(ID3D11Device* d) {
  if(device_==d)return true;
  *this=Timer{};
  D3D11_QUERY_DESC q{};q.Query=D3D11_QUERY_TIMESTAMP_DISJOINT;
  for(auto& slot:slots_) {
   if(FAILED(d->CreateQuery(&q,&slot.disjoint)))return false;
   D3D11_QUERY_DESC stamp{};stamp.Query=D3D11_QUERY_TIMESTAMP;
   for(unsigned i=0;i<stageCount;++i)
    if(FAILED(d->CreateQuery(&stamp,&slot.begin[i]))||FAILED(d->CreateQuery(&stamp,&slot.end[i])))return false;
  }
  device_=d;return true;
 }
 void poll(ID3D11DeviceContext* c) {
  for(auto& slot:slots_)if(slot.pending) {
   D3D11_QUERY_DATA_TIMESTAMP_DISJOINT dis{};
   if(c->GetData(slot.disjoint.Get(),&dis,sizeof(dis),D3D11_ASYNC_GETDATA_DONOTFLUSH)!=S_OK)continue;
   Sample s{};s.frame=slot.frame;s.mask=slot.mask;
   bool ready=true;
   for(unsigned i=0;i<stageCount;++i)if(slot.mask&(1u<<i)) {
    uint64_t a=0,b=0;
    if(c->GetData(slot.begin[i].Get(),&a,sizeof(a),D3D11_ASYNC_GETDATA_DONOTFLUSH)!=S_OK||
       c->GetData(slot.end[i].Get(),&b,sizeof(b),D3D11_ASYNC_GETDATA_DONOTFLUSH)!=S_OK) {ready=false;break;}
    if(dis.Frequency&&b>=a)s.ms[i]=1000.*double(b-a)/double(dis.Frequency);
   }
   if(!ready)continue;
   slot.pending=false;s.valid=!dis.Disjoint&&dis.Frequency&&s.mask;
   if(s.valid&&s.frame>sample_.frame)sample_=s;
  }
 }
public:
 bool begin(ID3D11Device* d,ID3D11DeviceContext* c) {
  if(!d||!c||!initialize(d))return false;
  poll(c);++frame_;
  auto& slot=slots_[frame_%slots_.size()];
  if(slot.pending)return false;
  active_=&slot;context_=c;slot.mask=0;slot.frame=frame_;
  c->Begin(slot.disjoint.Get());return true;
 }
 void start(Stage stage) {
  if(!active_)return;
  const unsigned i=unsigned(stage);active_->mask|=1u<<i;context_->End(active_->begin[i].Get());
 }
 void stop(Stage stage) {
  if(active_)context_->End(active_->end[unsigned(stage)].Get());
 }
 void finish() {
  if(!active_)return;
  context_->End(active_->disjoint.Get());active_->pending=true;active_=nullptr;context_=nullptr;
 }
 Sample sample()const{return sample_;}
};
class Frame {
 Timer* timer_=nullptr;
public:
 Frame(Timer& timer,ID3D11Device* d,ID3D11DeviceContext* c,bool enabled) {
  if(enabled&&timer.begin(d,c))timer_=&timer;
 }
 ~Frame(){finish();}
 Frame(const Frame&)=delete;Frame& operator=(const Frame&)=delete;
 Timer* get()const{return timer_;}
 void finish(){if(timer_){timer_->finish();timer_=nullptr;}}
};
class Scope {
 Timer* timer_;
 Stage stage_;
public:
 Scope(Timer* timer,Stage stage):timer_(timer),stage_(stage){if(timer_)timer_->start(stage_);}
 ~Scope(){if(timer_)timer_->stop(stage_);}
 Scope(const Scope&)=delete;Scope& operator=(const Scope&)=delete;
};
}
