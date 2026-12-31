#pragma once
#include <QStringList>
namespace cse::warp::viewer {
// Runs in a separate process while the interactive viewer is suspended.
int runMemoryBenchmark(const QStringList& arguments);
}
