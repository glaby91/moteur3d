#pragma once
#include <QImage>
#include <QJsonObject>
#include <QString>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace cse::warp::viewer {
// Compare RGB bytes in the captured output. This is a diagnostic metric,
// not a perceptual equivalence test or a pass/fail quality gate.
inline QJsonObject compareBenchmarkImages(const QImage& image,const QImage& reference) {
    if(image.isNull() || reference.isNull())return {{"status","invalid_image"}};
    if(image.size()!=reference.size())return {{"status","size_mismatch"}};
    const auto a=image.convertToFormat(QImage::Format_RGB32);
    const auto b=reference.convertToFormat(QImage::Format_RGB32);
    if(a.isNull() || b.isNull())return {{"status","conversion_failed"}};
    double absolute=0,squared=0;
    int maximum=0;
    uint64_t changed=0;
    for(int y=0;y<a.height();++y) {
        const auto* ar=reinterpret_cast<const QRgb*>(a.constScanLine(y));
        const auto* br=reinterpret_cast<const QRgb*>(b.constScanLine(y));
        for(int x=0;x<a.width();++x) {
            const int dr=std::abs(qRed(ar[x])-qRed(br[x]));
            const int dg=std::abs(qGreen(ar[x])-qGreen(br[x]));
            const int db=std::abs(qBlue(ar[x])-qBlue(br[x]));
            const int peak=std::max({dr,dg,db});
            maximum=std::max(maximum,peak);
            if(peak>8)++changed;
            absolute+=dr+dg+db;
            squared+=dr*dr+dg*dg+db*db;
        }
    }
    const double pixels=double(a.width())*a.height();
    return {{"status","compared"},{"mae_rgb",absolute/(3.*pixels)},
        {"rmse_rgb",std::sqrt(squared/(3.*pixels))},{"max_channel_delta",maximum},
        {"pixels_over_8_percent",100.*double(changed)/pixels}};
}
} // namespace cse::warp::viewer
