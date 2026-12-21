#pragma once
#include "backends/backend_catalog.h"
namespace cse::v17render {
constexpr int backendForRenderRow(int row) noexcept {
    return row==7||row==8?int(Backend::LumaTrace):row==9?int(Backend::NoRenderUltimate):row;
}
constexpr int ltProfileForRenderRow(int row) noexcept {
    return row==6?1:row==7?2:row==8?25:0;
}
constexpr int renderRowForBackend(int backend,int ltProfile=25) noexcept {
    return backend==int(Backend::LumaTrace)?(ltProfile==1?6:ltProfile==2?7:8):
        backend==int(Backend::NoRenderUltimate)?9:backend;
}
constexpr bool ltProfileSupportsEscargot(int profile) noexcept {
    return profile==2||profile==25||profile==3; // LT3 reserved until the temporal backend exists.
}
static_assert(backendForRenderRow(6)==6&&backendForRenderRow(7)==6&&backendForRenderRow(8)==6);
static_assert(backendForRenderRow(9)==7&&renderRowForBackend(7)==9);
static_assert(ltProfileForRenderRow(6)==1&&ltProfileForRenderRow(7)==2&&ltProfileForRenderRow(8)==25);
static_assert(!ltProfileSupportsEscargot(1)&&ltProfileSupportsEscargot(2)&&ltProfileSupportsEscargot(25));
}
