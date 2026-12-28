#pragma once

#include "../render_request.h"

#include <d3d11.h>
#include <wrl/client.h>
#include <DirectXMath.h>

#include <stdexcept>
#include <vector>

namespace cse::warp::render::dx11 {
using Microsoft::WRL::ComPtr;

void check(HRESULT hr, const char* operation);
ComPtr<ID3D11Buffer> buffer(ID3D11Device* device, UINT binding,
                            std::size_t size, const void* data = nullptr);

// One mesh in local space per resource. Per-instance normal matrices use the
// inverse transpose so a non-uniform scale or a sheared parent is supported.
class DrawList final {
public:
    bool sync(ID3D11Device* device, ID3D11DeviceContext* context,
              const SceneDrawView& view, RenderTelemetry& stats);
    void draw(ID3D11DeviceContext* context, const CameraView& camera,
              bool transparent, bool shadow, const DirectX::XMFLOAT4X4& viewProjection,
              bool enableCulling,
              ID3D11PixelShader* pixelShader,
              RenderTelemetry& stats);

private:
    struct Placement {
        DirectX::XMFLOAT4 world[3];
        DirectX::XMFLOAT4 normal[3];
    };
    struct Surface {
        ComPtr<ID3D11Buffer> constants;
        ComPtr<ID3D11ShaderResourceView> image;
        bool cutout = false;
    };
    struct Geometry {
        UINT firstIndex, indexCount;
        INT baseVertex;
        DirectX::XMFLOAT3 center;
        DirectX::XMFLOAT3 minimum, maximum;
    };
    struct Batch {
        Geometry geometry;
        UINT material, first, count;
    };
    struct Glass {
        Batch batch;
        float depth = 0;
    };

    void build(ID3D11Device* device, ID3D11DeviceContext* context,
               const SceneDrawView& view, RenderTelemetry& stats);
    static Placement place(const scene::Matrix4& world);
    SceneDrawView source_;
    bool compactedOpaque_=false, compactedGlass_=false;
    ComPtr<ID3D11Buffer> vertices_, indices_, instances_, glassInstances_, shadowInstances_;
    std::vector<Surface> surfaces_;
    std::vector<Batch> opaque_;
    std::vector<Glass> glass_;
    std::vector<Placement> placements_;
    std::vector<std::size_t> itemForSlot_;
};

} // namespace cse::warp::render::dx11
