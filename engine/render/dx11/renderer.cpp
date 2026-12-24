#include "renderer.h"
#include "draw_list.h"

#include <dxgi1_2.h>
#include <QImage>
#include <QString>

#include <chrono>
#include <cmath>
#include <cstring>
#include <iterator>

#include "sceneVS.h"
#include "scenePS.h"
#include "shadowVS.h"
#include "shadowPS.h"
#include "skyVS.h"
#include "skyPS.h"

namespace cse::warp::render::dx11 {
using namespace DirectX;
namespace {
constexpr UINT ShadowSize = 2048;

struct Frame {
    XMFLOAT4X4 viewProjection, lightProjection;
    XMFLOAT4 eye, sun, ambient, sunColor, rayRight, rayUp, rayForward;
};
static_assert(sizeof(Frame) == 240);

XMVECTOR point(scene::Vec3 p) {
    return XMVectorSet(float(p.x), float(p.y), float(p.z), 1);
}
XMVECTOR direction(scene::Vec3 p) {
    return XMVectorSet(float(p.x), float(p.y), float(p.z), 0);
}
XMFLOAT4 radiance(const LightColor& rgb, double intensity, ColorEncoding encoding) {
    auto channel = [&](double value) {
        return float(intensity * (encoding == ColorEncoding::SrgbEncoded ? std::pow(value, 2.2) : value));
    };
    return {channel(rgb.red), channel(rgb.green), channel(rgb.blue), 1};
}

Frame frameData(const RenderRequest& request) {
    const auto& camera = request.camera;
    const auto& light = request.lighting;
    const auto extent = request.output.extent;
    const auto eye = point(camera.position);
    const auto front = XMVector3Normalize(XMVectorSubtract(point(camera.target), eye));
    const auto side = XMVector3Cross(front, direction(camera.up));
    if (XMVectorGetX(XMVector3LengthSq(side)) < 1.e-10f)
        throw std::runtime_error("Camera up vector is parallel to its direction");
    const auto right = XMVector3Normalize(side);
    const auto up = XMVector3Cross(right, front);
    const float aspect = float(extent.width)/extent.height;
    const float authoredFov = XMConvertToRadians(float(camera.fieldOfViewDegrees));
    const float verticalFov = camera.fieldOfViewAxis == FieldOfViewAxis::Horizontal
        ? 2.f*std::atan(std::tan(authoredFov*0.5f)/aspect)
        : authoredFov;
    const float halfHeight = std::tan(verticalFov*0.5f);
    const auto view = XMMatrixLookToRH(eye, front, up);
    const auto projection = XMMatrixPerspectiveFovRH(verticalFov, aspect,
        float(camera.nearPlane), float(camera.farPlane));
    Frame frame{};
    XMStoreFloat4x4(&frame.viewProjection, view * projection);
    XMStoreFloat4(&frame.eye, eye);
    XMStoreFloat4(&frame.rayRight, XMVectorScale(right, halfHeight*aspect));
    XMStoreFloat4(&frame.rayUp, XMVectorScale(up, halfHeight));
    XMStoreFloat4(&frame.rayForward, front);
    frame.rayForward.w = float(request.options.exposure);

    const bool sunny = light.hasSun && light.sun.enabled && light.sun.intensity > 0;
    const auto sun = sunny ? XMVector3Normalize(direction(light.sun.direction)) : XMVectorSet(0,1,0,0);
    XMStoreFloat4(&frame.sun, sun);
    frame.sun.w = sunny ? float(light.sun.intensity) : 0;
    frame.sunColor = radiance(light.sun.color, 1, light.colorEncoding);
    frame.ambient = radiance(light.ambientColor, light.ambientIntensity, light.colorEncoding);
    frame.ambient.w = sunny && request.options.shadows ? 1.f/ShadowSize : 0.f;
    // Fixed world-space projection. Moving the camera cannot invalidate this depth map.
    const auto center = XMVectorSet(0, 6, 12, 1);
    const auto above = XMVectorAdd(center, XMVectorScale(sun, 170));
    const auto axis = std::abs(frame.sun.y) > 0.99f ? XMVectorSet(0,0,1,0) : XMVectorSet(0,1,0,0);
    const auto lightView = XMMatrixLookAtRH(above, center, axis);
    XMStoreFloat4x4(&frame.lightProjection, lightView * XMMatrixOrthographicRH(220, 220, 1, 350));
    return frame;
}

D3D11_TEXTURE2D_DESC depthDesc(UINT width, UINT height, bool readable) {
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = readable ? DXGI_FORMAT_R32_TYPELESS : DXGI_FORMAT_D32_FLOAT;
    desc.BindFlags = D3D11_BIND_DEPTH_STENCIL | (readable ? D3D11_BIND_SHADER_RESOURCE : 0);
    return desc;
}
} // namespace

struct Renderer::Impl {
    bool software;
    std::string adapter;
    HWND window = nullptr;
    Extent size;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain1> chain;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11DepthStencilView> depth, shadow;
    ComPtr<ID3D11ShaderResourceView> lightMap;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11VertexShader> vs, skyVertex, shadowVertex;
    ComPtr<ID3D11PixelShader> ps, skyPixel, shadowPixel;
    ComPtr<ID3D11RasterizerState> raster, shadowRaster;
    ComPtr<ID3D11SamplerState> filter, compare;
    ComPtr<ID3D11BlendState> blend;
    ComPtr<ID3D11DepthStencilState> readDepth;
    ComPtr<ID3D11Buffer> frameBuffer;
    DrawList scene;
    bool shadowReady = false;
    XMFLOAT4 lastSun{};

    explicit Impl(bool useSoftware) : software(useSoftware) {}
    void open(HWND hwnd, Extent extent);
    void pipeline();
    void resize(Extent extent);
    void draw(const RenderRequest& request, RenderTelemetry& stats);
    void readback(QImage& image);
};

void Renderer::Impl::open(HWND hwnd, Extent extent) {
    auto create = [&](D3D_DRIVER_TYPE type) {
        const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        return D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                 &level, 1, D3D11_SDK_VERSION, device.ReleaseAndGetAddressOf(),
                                 nullptr, context.ReleaseAndGetAddressOf());
    };
    if (software || FAILED(create(D3D_DRIVER_TYPE_HARDWARE))) {
        check(create(D3D_DRIVER_TYPE_WARP), "D3D11CreateDevice (WARP)");
        software = true;
    }
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> gpu;
    ComPtr<IDXGIFactory2> factory;
    check(device.As(&dxgi), "Get DXGI device");
    check(dxgi->GetAdapter(&gpu), "Get DXGI adapter");
    check(gpu->GetParent(IID_PPV_ARGS(&factory)), "Get DXGI factory");
    DXGI_ADAPTER_DESC desc{};
    check(gpu->GetDesc(&desc), "Adapter description");
    adapter = QString::fromWCharArray(desc.Description).toStdString();
    if (software) adapter += " (WARP logiciel)";
    DXGI_SWAP_CHAIN_DESC1 info{};
    info.Width = extent.width;
    info.Height = extent.height;
    info.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    info.SampleDesc.Count = 1;
    info.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    info.BufferCount = 2;
    info.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    info.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    check(factory->CreateSwapChainForHwnd(device.Get(), hwnd, &info, nullptr, nullptr, &chain),
          "CreateSwapChainForHwnd");
    factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);
    pipeline();
    window = hwnd;
    resize(extent);
}

void Renderer::Impl::resize(Extent extent) {
    if (target && size.width == extent.width && size.height == extent.height) return;
    if (target) {
        context->OMSetRenderTargets(0, nullptr, nullptr);
        target.Reset();
        depth.Reset();
        check(chain->ResizeBuffers(0, extent.width, extent.height, DXGI_FORMAT_UNKNOWN, 0), "ResizeBuffers");
    }
    ComPtr<ID3D11Texture2D> back, z;
    check(chain->GetBuffer(0, IID_PPV_ARGS(&back)), "Get back buffer");
    check(device->CreateRenderTargetView(back.Get(), nullptr, &target), "Create target");
    const auto desc = depthDesc(extent.width, extent.height, false);
    check(device->CreateTexture2D(&desc, nullptr, &z), "Create depth buffer");
    check(device->CreateDepthStencilView(z.Get(), nullptr, &depth), "View depth buffer");
    size = extent;
}

void Renderer::Impl::pipeline() {
    check(device->CreateVertexShader(sceneVS, sizeof(sceneVS), nullptr, &vs), "Scene VS");
    check(device->CreatePixelShader(scenePS, sizeof(scenePS), nullptr, &ps), "Scene PS");
    check(device->CreateVertexShader(skyVS, sizeof(skyVS), nullptr, &skyVertex), "Sky VS");
    check(device->CreatePixelShader(skyPS, sizeof(skyPS), nullptr, &skyPixel), "Sky PS");
    check(device->CreateVertexShader(shadowVS, sizeof(shadowVS), nullptr, &shadowVertex), "Shadow VS");
    check(device->CreatePixelShader(shadowPS, sizeof(shadowPS), nullptr, &shadowPixel), "Shadow PS");
    constexpr auto vertex = D3D11_INPUT_PER_VERTEX_DATA;
    constexpr auto instance = D3D11_INPUT_PER_INSTANCE_DATA;
    constexpr auto row = DXGI_FORMAT_R32G32B32A32_FLOAT;
    const D3D11_INPUT_ELEMENT_DESC elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, vertex, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, vertex, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, vertex, 0},
        {"WORLD", 0, row, 1, 0, instance, 1}, {"WORLD", 1, row, 1, 16, instance, 1},
        {"WORLD", 2, row, 1, 32, instance, 1}, {"NROW", 0, row, 1, 48, instance, 1},
        {"NROW", 1, row, 1, 64, instance, 1}, {"NROW", 2, row, 1, 80, instance, 1}
    };
    check(device->CreateInputLayout(elements, UINT(std::size(elements)), sceneVS, sizeof(sceneVS), &layout),
          "Create instance layout");
    frameBuffer = buffer(device.Get(), D3D11_BIND_CONSTANT_BUFFER, sizeof(Frame));

    D3D11_SAMPLER_DESC sampler{};
    sampler.Filter = D3D11_FILTER_ANISOTROPIC;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    sampler.MaxAnisotropy = 4;
    sampler.MaxLOD = D3D11_FLOAT32_MAX;
    sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
    check(device->CreateSamplerState(&sampler, &filter), "Create material sampler");
    sampler.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    check(device->CreateSamplerState(&sampler, &compare), "Create depth sampler");
    D3D11_RASTERIZER_DESC rs{};
    rs.FillMode = D3D11_FILL_SOLID;
    rs.CullMode = D3D11_CULL_NONE;
    rs.DepthClipEnable = TRUE;
    check(device->CreateRasterizerState(&rs, &raster), "Create raster state");
    rs.SlopeScaledDepthBias = 1.4f;
    rs.DepthBias = 300;
    rs.DepthBiasClamp = 0.0007f;
    check(device->CreateRasterizerState(&rs, &shadowRaster), "Shadow raster state");

    D3D11_DEPTH_STENCIL_DESC ds{};
    ds.DepthEnable = TRUE;
    ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    ds.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    check(device->CreateDepthStencilState(&ds, &readDepth), "Create read-only depth state");
    D3D11_BLEND_DESC bs{};
    auto& rt = bs.RenderTarget[0];
    rt.BlendEnable = TRUE;
    rt.SrcBlend = D3D11_BLEND_SRC_ALPHA;
    rt.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    rt.SrcBlendAlpha = D3D11_BLEND_ONE;
    rt.DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    rt.BlendOp = rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    check(device->CreateBlendState(&bs, &blend), "Create glass blend state");

    const auto depthInfo = depthDesc(ShadowSize, ShadowSize, true);
    ComPtr<ID3D11Texture2D> lightDepth;
    check(device->CreateTexture2D(&depthInfo, nullptr, &lightDepth), "Create shadow map");
    D3D11_DEPTH_STENCIL_VIEW_DESC dsv{};
    dsv.Format = DXGI_FORMAT_D32_FLOAT;
    dsv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    check(device->CreateDepthStencilView(lightDepth.Get(), &dsv, &shadow), "Shadow depth view");
    D3D11_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = DXGI_FORMAT_R32_FLOAT;
    srv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    srv.Texture2D.MipLevels = 1;
    check(device->CreateShaderResourceView(lightDepth.Get(), &srv, &lightMap), "Sample shadow map");
}

void Renderer::Impl::draw(const RenderRequest& request, RenderTelemetry& stats) {
    auto* ctx = context.Get();
    const auto frame = frameData(request);
    if (scene.sync(device.Get(), ctx, request.scene, stats)) shadowReady = false;
    ctx->UpdateSubresource(frameBuffer.Get(), 0, nullptr, &frame, 0, 0);
    stats.bytesUploaded += sizeof(frame);
    ctx->VSSetConstantBuffers(0, 1, frameBuffer.GetAddressOf());
    ctx->PSSetConstantBuffers(0, 1, frameBuffer.GetAddressOf());
    ctx->PSSetSamplers(0, 1, filter.GetAddressOf());
    ctx->PSSetSamplers(1, 1, compare.GetAddressOf());
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->OMSetBlendState(nullptr, nullptr, UINT_MAX);
    ctx->OMSetDepthStencilState(nullptr, 0);
    if (frame.ambient.w > 0 && (!shadowReady || lastSun.x != frame.sun.x ||
        lastSun.y != frame.sun.y || lastSun.z != frame.sun.z)) {
        ID3D11ShaderResourceView* empty = nullptr;
        ctx->PSSetShaderResources(1, 1, &empty);
        ctx->OMSetRenderTargets(0, nullptr, shadow.Get());
        ctx->ClearDepthStencilView(shadow.Get(), D3D11_CLEAR_DEPTH, 1, 0);
        const D3D11_VIEWPORT viewport{0, 0, float(ShadowSize), float(ShadowSize), 0, 1};
        ctx->RSSetViewports(1, &viewport);
        ctx->RSSetState(shadowRaster.Get());
        ctx->IASetInputLayout(layout.Get());
        ctx->VSSetShader(shadowVertex.Get(), nullptr, 0);
        scene.draw(ctx, request.camera, false, true, frame.viewProjection, false, shadowPixel.Get(), stats);
        lastSun = frame.sun;
        shadowReady = true;
    }

    const D3D11_VIEWPORT viewport{0, 0, float(size.width), float(size.height), 0, 1};
    ctx->RSSetViewports(1, &viewport);
    ctx->RSSetState(raster.Get());
    ctx->OMSetRenderTargets(1, target.GetAddressOf(), depth.Get());
    ctx->ClearDepthStencilView(depth.Get(), D3D11_CLEAR_DEPTH, 1, 0);
    ctx->PSSetShaderResources(1, 1, lightMap.GetAddressOf());
    ctx->IASetInputLayout(nullptr);
    ctx->OMSetDepthStencilState(readDepth.Get(), 0);
    ctx->VSSetShader(skyVertex.Get(), nullptr, 0);
    ctx->PSSetShader(skyPixel.Get(), nullptr, 0);
    ctx->Draw(3, 0);
    ++stats.drawCalls;
    ++stats.trianglesSubmitted;

    ctx->IASetInputLayout(layout.Get());
    ctx->VSSetShader(vs.Get(), nullptr, 0);
    ctx->OMSetDepthStencilState(nullptr, 0);
    // Keep the V18.002-compatible renderer as the shipped default. Object
    // frustum culling remains experimental until parity is confirmed on real GPUs.
    scene.draw(ctx, request.camera, false, false, frame.viewProjection, false, ps.Get(), stats);
    ctx->OMSetDepthStencilState(readDepth.Get(), 0);
    ctx->OMSetBlendState(blend.Get(), nullptr, UINT_MAX);
    scene.draw(ctx, request.camera, true, false, frame.viewProjection, false, ps.Get(), stats);
}

void Renderer::Impl::readback(QImage& image) {
    ComPtr<ID3D11Texture2D> back, staging;
    check(chain->GetBuffer(0, IID_PPV_ARGS(&back)), "Get image buffer");
    D3D11_TEXTURE2D_DESC desc{};
    back->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = desc.MiscFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    check(device->CreateTexture2D(&desc, nullptr, &staging), "Create capture buffer");
    context->CopyResource(staging.Get(), back.Get());
    image = QImage(int(size.width), int(size.height), QImage::Format_RGBA8888);
    if (image.isNull()) throw std::runtime_error("Cannot allocate capture");
    D3D11_MAPPED_SUBRESOURCE mapped{};
    check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "Read back frame");
    for (UINT y = 0; y < size.height; ++y)
        std::memcpy(image.scanLine(y), static_cast<const BYTE*>(mapped.pData) + y*mapped.RowPitch,
                    size.width*4);
    context->Unmap(staging.Get(), 0);
}

Renderer::Renderer(bool software) : impl_(std::make_unique<Impl>(software)) {}
Renderer::~Renderer() = default;
std::string Renderer::adapter() const { return impl_->adapter; }

RenderResult Renderer::render(const RenderRequest& request, QImage* capture) {
    RenderResult result;
    result.backendId = request.backendId;
    result.frameId = request.frameId;
    result.sceneRevision = request.scene.transformRevision;
    const auto& output = request.output;
    if (!validateRenderRequest(request, result.message) || request.backendId != "dx11" ||
        output.kind != OutputKind::NativeTarget || output.nativeApi != GraphicsApi::Direct3D11 ||
        !output.native.window || output.format != PixelFormat::Rgba8Unorm ||
        request.options.sampleCount != 1) {
        result.status = RenderStatus::InvalidRequest;
        if (result.message.empty()) result.message = "DX11 requires an HWND and single-sample RGBA8 output";
        return result;
    }
    const auto start = std::chrono::steady_clock::now();
    try {
        const auto hwnd = reinterpret_cast<HWND>(output.native.window);
        if (impl_->window && impl_->window != hwnd) impl_ = std::make_unique<Impl>(impl_->software);
        if (!impl_->window) impl_->open(hwnd, output.extent);
        else impl_->resize(output.extent);
        impl_->draw(request, result.telemetry);
        if (capture) impl_->readback(*capture);
        check(impl_->chain->Present(1, 0), "Present");
        result.status = RenderStatus::Success;
    } catch (const std::exception& e) {
        result.message = e.what();
        result.status = impl_->device && FAILED(impl_->device->GetDeviceRemovedReason())
                          ? RenderStatus::DeviceLost : RenderStatus::Failed;
        impl_ = std::make_unique<Impl>(impl_->software);
    }
    result.telemetry.cpuMilliseconds = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - start).count();
    return result;
}
} // namespace cse::warp::render::dx11
