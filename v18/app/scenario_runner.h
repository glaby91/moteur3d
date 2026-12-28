#pragma once
#include <QStringList>

namespace cse::warp::viewer {
// Runs a JSON scenario in a separate viewer process. No UI is created.
int runScenario(const QStringList& arguments);
}
