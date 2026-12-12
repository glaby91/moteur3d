#pragma once
#include <QImage>
#include <cstdint>
#include <limits>
#include <memory>
#include <utility>
#include <vector>
namespace cse::v17render {
inline QImage takePixelImage(std::vector<uint32_t>&& pixels,int w,int h){
    if(w<=0||h<=0||size_t(w)>std::numeric_limits<size_t>::max()/size_t(h)||
       pixels.size()!=size_t(w)*size_t(h)||
       size_t(w)>size_t(std::numeric_limits<qsizetype>::max())/sizeof(uint32_t))return {};
    // The heap vector owns aligned, writable ARGB32 data until Qt releases
    // the final shared image reference. Native backend libraries remain loaded.
    auto owner=std::make_unique<std::vector<uint32_t>>(std::move(pixels));
    auto cleanup=[](void* p){delete static_cast<std::vector<uint32_t>*>(p);};
    QImage image(reinterpret_cast<uchar*>(owner->data()),w,h,
                 qsizetype(w)*sizeof(uint32_t),QImage::Format_ARGB32,cleanup,owner.get());
    if(!image.isNull())owner.release();
    return image;
}
}
