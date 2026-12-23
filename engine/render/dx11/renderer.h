#pragma once

#include "../render_request.h"

#include <memory>
#include <string>

class QImage;

namespace cse::warp::render::dx11 {

// The caller owns the native window. Only an explicit capture reads pixels back.
class Renderer final {
public:
    explicit Renderer(bool software = false);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    RenderResult render(const RenderRequest& request, QImage* capture = nullptr);
    std::string adapter() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace cse::warp::render::dx11
