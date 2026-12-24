#pragma once
#include <QString>
namespace cse::warp::viewer {
// Only the two explicitly named benchmark data files may be uploaded.
bool storeBenchmarkOnGitHub(const QString& repository,const QString& directory,
                            QString& error);
}
