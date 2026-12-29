#include "../app/benchmark_backend_check.h"
#include "../app/benchmark_image_compare.h"
#include "../app/benchmark_profile_compare.h"
#include <cmath>

int main() {
    using namespace cse::warp::viewer;
    const QJsonObject good{{"backend","vulkan"},{"execution_backend","vulkan"}};
    if(!benchmarkBackendError("vulkan","vulkan",good).isEmpty())return 1;
    if(benchmarkBackendError("dx11_raster","vulkan",good).isEmpty())return 2;
    if(benchmarkBackendError("vulkan","vulkan",{}).isEmpty())return 3;
    auto fallback=good;fallback.insert("feature_fallback",true);
    if(benchmarkBackendError("vulkan","vulkan",fallback).isEmpty())return 4;
    QImage a(2,1,QImage::Format_RGB32),b(2,1,QImage::Format_RGB32);
    a.fill(qRgb(0,0,0));b.fill(qRgb(0,0,0));b.setPixel(0,0,qRgb(12,0,0));
    const auto comparison=compareBenchmarkImages(a,b);
    if(comparison.value("status")!="compared" ||
       std::abs(comparison.value("mae_rgb").toDouble()-2.)>1e-8 ||
       std::abs(comparison.value("pixels_over_8_percent").toDouble()-50.)>1e-8)return 5;
    if(compareBenchmarkImages(a,QImage(1,1,QImage::Format_RGB32)).value("status")!="size_mismatch")return 6;
    const QJsonObject oldRow{{"name","geometry"},{"reported_frames",2},{"mean_exclusive_ms",100.}};
    const QJsonObject newRow{{"name","geometry"},{"reported_frames",2},{"mean_exclusive_ms",90.}};
    const auto profiles=compareBenchmarkProfiles({{"main",QJsonArray{oldRow}}},
                                                 {{"main",QJsonArray{newRow}}});
    const auto rows=profiles.value("main").toArray();
    if(rows.size()!=1 || !rows[0].toObject().value("target_met").toBool() ||
       std::abs(rows[0].toObject().value("gain_percent").toDouble()-10.)>1.e-8)return 7;
    const auto missing=compareBenchmarkProfiles({{"main",QJsonArray{oldRow}}},{});
    if(missing.value("main").toArray().at(0).toObject().value("status")!="current_missing")return 8;
    return 0;
}
