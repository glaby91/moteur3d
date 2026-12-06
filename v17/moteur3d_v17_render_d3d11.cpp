#include "moteur3d_v17_render.h"

namespace cse::v17render {

BackendResult renderD3D11Raster(const Request& request,const m3d::Camera& camera,
                                const m3d::ShadowMap& shadow){
    BackendResult result;
    const auto& scene=request.scene->renderScene;

    // DXGI and Vulkan never share device state on the persistent render worker.
    m3d::releaseVulkanDirectForCurrentThread();
    m3d::releaseVulkanPreviewForCurrentThread();

    QString escargotFailure;
    if(request.escargot){
#ifndef CSE_BACKEND_BUILD
        BackendResult optical=renderD3D11EscargotRaster(request,camera,shadow);
        if(optical.ok)return optical;
        escargotFailure=QString::fromStdWString(optical.reason);
#else
        // The modular D3D11 raster DLL is intentionally independent from the
        // LumaTrace DLL, which owns the HLSL Escargot entry point.
        escargotFailure=QStringLiteral("HLSL Escargot is provided by the LumaTrace module");
#endif
    }
    if(request.directPresent){
        result.ok=m3d::renderDirectX11Native(scene,shadow,camera,request.width,request.height,
            reinterpret_cast<void*>(request.nativeHandle),result.stats,result.reason);
        if(!result.ok){
            const std::wstring nativeReason=result.reason;
            result.nativeFailure=QString::fromStdWString(nativeReason);
            m3d::releaseDirectX11NativeForCurrentThread();
            result.reason.clear();
            result.ok=m3d::renderDirectX11Preview(scene,shadow,camera,request.width,request.height,
                result.pixels,result.stats,result.reason);
            result.nativeFallback=result.ok;
            if(!result.ok){
                const std::wstring previewReason=result.reason;
                result.reason=L"DXGI native presentation failed: "+nativeReason+
                    L"; DirectX 11 image preview also failed: "+previewReason;
            }
        }
    }else{
        result.ok=m3d::renderDirectX11Preview(scene,shadow,camera,request.width,request.height,
            result.pixels,result.stats,result.reason);
    }
    if(request.escargot){
        if(result.ok){
            result.nativeFallback=true;
            result.nativeFailure=QStringLiteral("Z Escargot D3D11 indisponible : %1").arg(escargotFailure);
            result.renderer+=QStringLiteral(" — secours raster standard");
        }else if(!escargotFailure.isEmpty()){
            result.reason=L"Z Escargot D3D11: "+escargotFailure.toStdWString()+L"; DirectX 11 raster: "+result.reason;
        }
    }
    return result;
}

} // namespace cse::v17render
