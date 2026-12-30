#include "../../v17/escargot/reflection_budget.h"
#include "../../v17/escargot/ze2_temporal.h"
#include <iostream>
#include <limits>

using namespace m3d::escargot::projected;
#define CHECK(x) do { if(!(x)){std::cerr<<"Failed at line "<<__LINE__<<": " #x "\n";return 1;} } while(false)

int main(){
    CHECK(geodeExterior("v653_zorb_facet_007_0_out"));
    CHECK(geodeExterior("v653_zorb_facet_007_0_out_left"));
    CHECK(geodeExterior("v652_zorb_facet_123_1_out_left"));
    CHECK(geodeExterior("v650_zorb_facet_123_1_out"));
    CHECK(!geodeExterior("v653_zorb_facet_007_0_in"));
    CHECK(!geodeExterior("v653_zorb_frame_left"));
    CHECK(!geodeExterior("other_v653_zorb_facet_007_0_out"));
    CHECK(geodeExterior("v18_0123456789abcdef",true,true));
    CHECK(!geodeExterior("v18_0123456789abcdef",true,false));
    CHECK(!geodeExterior("v18_0123456789abcdef",false,true));
    CHECK(geodeExterior("v653_zorb_facet_007_0_out",false,false));
    CHECK(m3d::escargot::ze2::holdSources(.01f,4.f,.001f,1.f,2,960,3));
    CHECK(!m3d::escargot::ze2::holdSources(1.f,4.f,.001f,1.f,2,960,3));
    CHECK(!m3d::escargot::ze2::holdSources(.01f,4.f,.001f,1.f,20,960,3));

    GeodeReservation reservation(120000,6);
    CHECK(!reservation.claim(6,32));
    CHECK(!reservation.claim(0,0));
    CHECK(reservation.claim(0,8192));
    CHECK(!reservation.claim(0,1));
    CHECK(reservation.claim(4,512));
    CHECK(!reservation.claim(4,1));
    CHECK(reservation.claim(1,8192));
    CHECK(reservation.claim(2,8192));
    CHECK(reservation.claim(3,8192));
    CHECK(!reservation.claim(5,8192));
    CHECK(reservation.used()==33280);

    ReflectionBudget b;
    CHECK(b.limit()==120000);
    b.remember(1,120000,119000,1.0,true);
    CHECK(!b.gpu(2,1,10));
    CHECK(!b.gpu(1,1,std::numeric_limits<double>::quiet_NaN()));
    CHECK(!b.gpu(1,1,12));
    CHECK(!b.gpu(1,1,12));
    for(unsigned i=2;i<8;++i)CHECK(!b.gpu(1,i,12));
    CHECK(b.gpu(1,8,12));
    CHECK(b.limit()==250000);
    CHECK(!b.gpu(1,9,40));
    b.remember(2,250000,249000,1.0,false);
    for(unsigned i=10;i<22;++i)CHECK(!b.gpu(2,i,12));
    CHECK(b.limit()==250000);
    b.remember(3,250000,249000,1.0,true);
    for(unsigned i=22;i<29;++i)CHECK(!b.gpu(3,i,12));
    CHECK(b.gpu(3,29,12));
    CHECK(b.limit()==400000);
    b.remember(4,400000,350000,1.0,true);
    CHECK(!b.gpu(4,30,30));
    CHECK(!b.gpu(4,31,30));
    CHECK(b.gpu(4,32,30));
    CHECK(b.limit()==250000);
    CHECK(!b.remember(5,250000,240000,6.0,true));
    CHECK(!b.remember(8,250000,240000,6.0,true));
    CHECK(b.remember(9,250000,240000,6.0,true)); CHECK(b.limit()==120000);
    b.remember(6,120000,100000,1.0,true);
    CHECK(!b.gpu(6,36,30)); CHECK(!b.gpu(6,37,30));
    CHECK(b.gpu(6,38,30)); CHECK(b.limit()==60000);
    b.remember(7,60000,60000,8.0,true);
    CHECK(!b.gpu(7,39,40)); CHECK(b.limit()==60000);

    ReflectionBudget fixed(false);
    fixed.remember(1,120000,120000,1.0,true);
    for(unsigned i=1;i<20;++i)CHECK(!fixed.gpu(1,i,12));
    CHECK(fixed.limit()==120000);
    std::cout<<"Reflection budget and geode admission tests passed.\n";
}
