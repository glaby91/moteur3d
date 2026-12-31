#pragma once
#include "../../engine/render/temporal_contract.h"

namespace cse::temporal {
template<class Frame,class Catalogue>
using VisibilityMemo=cse::warp::temporal::VisibilityMemo<Frame,Catalogue>;
}
