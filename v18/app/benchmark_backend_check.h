#pragma once
#include <QJsonObject>
#include <QString>

namespace cse::warp::viewer {
inline QString benchmarkBackendError(const QString& requested,const QString& selected,const QJsonObject& diag) {
    if(selected!=requested)return "Backend hôte différent · "+selected;
    const auto reported=diag.value("backend").toString();
    const auto executed=diag.value("execution_backend").toString();
    if(reported.isEmpty() || executed.isEmpty())return "Exécution backend non confirmée par le module";
    if(reported!=requested || executed!=requested)
        return "Backend exécuté différent · "+reported+" / "+executed;
    if(diag.value("feature_fallback").toBool())
        return "Repli de fonctionnalité · "+diag.value("feature_failure").toString();
    return {};
}
} // namespace cse::warp::viewer
