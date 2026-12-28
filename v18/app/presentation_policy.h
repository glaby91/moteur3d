#pragma once
namespace cse::warp::viewer {
enum class PresentationRoute { Offscreen, NativeBackend, GpuUpload };
constexpr PresentationRoute presentationRoute(bool nativeTarget, bool backendSupportsNative,
                                              bool readbackRequired) noexcept {
    return !nativeTarget ? PresentationRoute::Offscreen :
        backendSupportsNative && !readbackRequired ? PresentationRoute::NativeBackend :
        PresentationRoute::GpuUpload;
}
}
