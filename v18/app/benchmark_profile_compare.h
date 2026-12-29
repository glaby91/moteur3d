#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <cmath>
#include <initializer_list>
#include <map>

namespace cse::warp::viewer {
// Compare exclusive time within the same scenario and hardware. Missing
// instrumentation is reported explicitly and never counted as a speedup.
inline QJsonObject compareBenchmarkProfiles(const QJsonObject& before,const QJsonObject& after) {
    constexpr double target=5.;
    QJsonObject result{{"target_percent",target}};
    for(const QString& group:{QStringLiteral("main"),QStringLiteral("workers"),QStringLiteral("gpu")}) {
        std::map<QString,double> baseline,current;
        const auto collect=[](const QJsonArray& rows,auto& out) {
            for(const auto& v:rows) {
                const auto row=v.toObject();const auto name=row.value("name").toString();
                const double ms=row.value("mean_exclusive_ms").toDouble(-1.);
                if(!name.isEmpty() && row.value("reported_frames").toInt()>0 && std::isfinite(ms) && ms>0.)
                    out[name]=ms;
            }
        };
        collect(before.value(group).toArray(),baseline);
        collect(after.value(group).toArray(),current);
        QJsonArray rows;
        for(const auto& item:baseline) {
            const auto found=current.find(item.first);
            QJsonObject row{{"name",item.first},{"baseline_ms",item.second}};
            if(found==current.end())row.insert("status","current_missing");
            else {
                const double gain=100.*(item.second-found->second)/item.second;
                row.insert("status","matched");row.insert("current_ms",found->second);
                row.insert("gain_percent",gain);row.insert("target_met",gain>=target);
            }
            rows.append(row);
        }
        for(const auto& item:current)if(!baseline.count(item.first))
            rows.append(QJsonObject{{"name",item.first},{"current_ms",item.second},{"status","baseline_missing"}});
        result.insert(group,rows);
    }
    return result;
}
inline QJsonArray compareBenchmarkUpdates(const QJsonObject& before,const QJsonObject& after) {
    QJsonArray rows;
    for(const QString& name:{QStringLiteral("transforms"),QStringLiteral("bvh_refit"),
                            QStringLiteral("visibility"),QStringLiteral("optical_catalogue")}) {
        const double a=before.value(name).toObject().value("p50_ms").toDouble(-1.);
        const double b=after.value(name).toObject().value("p50_ms").toDouble(-1.);
        QJsonObject row{{"name",name}};
        if(std::isfinite(a) && std::isfinite(b) && a>0. && b>0.) {
            const double gain=100.*(a-b)/a;
            row.insert("status","matched");row.insert("baseline_ms",a);row.insert("current_ms",b);
            row.insert("gain_percent",gain);row.insert("target_met",gain>=5.);
        } else row.insert("status","measurement_missing");
        rows.append(row);
    }
    return rows;
}
} // namespace cse::warp::viewer
