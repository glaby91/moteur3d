#include "gpu_presenter.h"
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>
#include <cstdio>
#endif

namespace cse::warp::viewer {
#ifdef _WIN32
using Microsoft::WRL::ComPtr;
struct GpuPresenter::State {
    HWND window=nullptr;
    QSize size;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> chain;
    ComPtr<ID3D11Texture2D> backBuffer;
    void release() {
        backBuffer.Reset();
        if (context) { context->ClearState(); context->Flush(); }
        chain.Reset(); context.Reset(); device.Reset(); window=nullptr; size={};
    }
    ~State() { release(); }
};
static QString failure(const char* operation, HRESULT hr) {
    return QString("%1 (0x%2)").arg(QString::fromLatin1(operation))
        .arg(quint32(hr),8,16,QChar('0'));
}
GpuPresenter::GpuPresenter() : state_(std::make_unique<State>()) {}
GpuPresenter::~GpuPresenter() = default;
bool GpuPresenter::present(quintptr token, const QImage& source, bool software, QString& error) {
    auto& s=*state_;
    const auto window=reinterpret_cast<HWND>(token);
    if (!window || !IsWindow(window) || source.isNull()) { error="Cible GPU invalide"; return false; }
    const QImage image=source.format()==QImage::Format_ARGB32 ? source : source.convertToFormat(QImage::Format_ARGB32);
    if (s.window!=window) s.release();
    if (!s.chain) {
        DXGI_SWAP_CHAIN_DESC desc{};
        desc.BufferDesc.Width=UINT(image.width()); desc.BufferDesc.Height=UINT(image.height());
        desc.BufferDesc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count=1; desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount=2; desc.OutputWindow=window; desc.Windowed=TRUE;
        desc.SwapEffect=DXGI_SWAP_EFFECT_DISCARD;
        const auto driver=software ? D3D_DRIVER_TYPE_WARP : D3D_DRIVER_TYPE_HARDWARE;
        HRESULT hr=D3D11CreateDeviceAndSwapChain(nullptr,driver,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            nullptr,0,D3D11_SDK_VERSION,&desc,&s.chain,&s.device,nullptr,&s.context);
        if (FAILED(hr)) { s.release(); error=failure("Création DX11",hr); return false; }
        s.window=window; s.size=image.size();
    }
    if (s.size!=image.size()) {
        s.backBuffer.Reset(); s.context->ClearState(); s.context->Flush();
        const HRESULT hr=s.chain->ResizeBuffers(0,UINT(image.width()),UINT(image.height()),DXGI_FORMAT_UNKNOWN,0);
        if (FAILED(hr)) { s.release(); error=failure("Redimensionnement DX11",hr); return false; }
        s.size=image.size();
    }
    if (!s.backBuffer) {
        const HRESULT hr=s.chain->GetBuffer(0,IID_PPV_ARGS(&s.backBuffer));
        if (FAILED(hr)) { s.release(); error=failure("Tampon DX11",hr); return false; }
    }
    s.context->UpdateSubresource(s.backBuffer.Get(),0,nullptr,image.constBits(),UINT(image.bytesPerLine()),0);
    const HRESULT hr=s.chain->Present(0,0);
    if (FAILED(hr)) { s.release(); error=failure("Présentation DX11",hr); return false; }
    return true;
}
#else
struct GpuPresenter::State {};
GpuPresenter::GpuPresenter() : state_(std::make_unique<State>()) {}
GpuPresenter::~GpuPresenter() = default;
bool GpuPresenter::present(quintptr, const QImage&, bool, QString& error) {
    error="Présentation native indisponible sur cette plateforme"; return false;
}
#endif
}
