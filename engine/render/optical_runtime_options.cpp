#include "optical_runtime_options.h"

namespace cse::warp::optical {
Options& currentOptions() {
    thread_local Options options;
    return options;
}
}
