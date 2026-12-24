#pragma once
#include <QStringList>
namespace cse::warp::viewer {
// Runs in a separate process. No screenshots are generated.
int runBenchmark(const QStringList& arguments);
}
