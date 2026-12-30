#include "../../engine/render/image_grade.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
using namespace cse::warp::render;

int main() {
    bool ok=true;
    const auto check=[&](bool v,const char* msg){if(!v){std::fprintf(stderr,"%s\n",msg);ok=false;}};
    std::array<unsigned char,26> data{};
    data.fill(0x5a);
    const std::uint32_t red=0x7fff0000u,green=0x1100ff00u,white=0x80ffffffu,black=0xff000000u;
    std::memcpy(data.data()+1,&red,4);std::memcpy(data.data()+5,&green,4);
    std::memcpy(data.data()+13,&white,4);std::memcpy(data.data()+17,&black,4);
    const auto original=data;
    ImageGrade grade{};
    check(!imageGradeActive(grade) && applyImageGradeArgb32(data.data()+1,2,2,12,grade) &&
          data==original,"disabled leaves bytes unchanged");
    grade.enabled=true;
    check(!imageGradeActive(grade) && applyImageGradeArgb32(data.data()+1,2,2,12,grade) &&
          data==original,"identity leaves bytes unchanged");
    grade.saturation=0;
    check(applyImageGradeArgb32(data.data()+1,2,2,12,grade),"grayscale");
    std::uint32_t p=0;std::memcpy(&p,data.data()+1,4);
    check((p>>24)==0x7f && ((p>>16)&255)==((p>>8)&255) && ((p>>8)&255)==(p&255),"alpha and grayscale");
    check(data[0]==0x5a && data[9]==0x5a && data[10]==0x5a && data[11]==0x5a &&
          data[12]==0x5a && data[21]==0x5a && data[25]==0x5a,"padding preserved");
    data=original;grade={true,1.f,1.f,1.f};
    check(applyImageGradeArgb32(data.data()+1,2,2,12,grade),"vignette");
    std::memcpy(&p,data.data()+13,4);
    check((p>>24)==0x80 && (p&255)<255,"vignette darkens without changing alpha");
    data=original;grade={true,1.f,2.f,0.f};
    check(applyImageGradeArgb32(data.data()+1,2,2,12,grade),"contrast");
    data=original;grade.saturation=std::numeric_limits<float>::quiet_NaN();
    check(!applyImageGradeArgb32(data.data()+1,2,2,12,grade) && data==original,"invalid setting is atomic");
    check(!applyImageGradeArgb32(data.data(),2,2,7,ImageGrade{}),"short stride rejected");
    check(!applyImageGradeArgb32(nullptr,2,2,8,ImageGrade{}),"null buffer rejected");
    check(!applyImageGradeArgb32(data.data(),0,2,8,ImageGrade{}),"empty extent rejected");
    check(!applyImageGradeArgb32(data.data(),1,2,(std::numeric_limits<std::size_t>::max)(),ImageGrade{}),
          "overflow rejected");
    return ok?0:1;
}
