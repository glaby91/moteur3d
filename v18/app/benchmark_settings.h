#pragma once
#include "../../engine/render/render_request.h"
#include <QJsonObject>
#include <QString>
#include <vector>

namespace cse::warp::viewer {
struct BenchmarkVariant {
    QString name;
    render::RenderOptions options;
};
struct BenchmarkSettings {
    std::vector<BenchmarkVariant> variants;
    int width=0, height=0;
};
bool applyBenchmarkOptions(const QJsonObject& json, render::RenderOptions& options, QString& error);
bool loadBenchmarkSettings(const QString& path, BenchmarkSettings& settings, QString& error);
QJsonObject benchmarkOptionsJson(const render::RenderOptions& options);
}

