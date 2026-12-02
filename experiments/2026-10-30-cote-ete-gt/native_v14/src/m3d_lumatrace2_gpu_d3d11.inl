// Implementation of Compute's extended diffuse-light path. Included once by m3d_lumatrace_gpu_d3d11.cpp inside m3d::lumatrace_gpu.
void Compute::resetExtended() noexcept {
    extendedPlan_=lumatrace2::Plan{};
    extendedMapSrv_.Reset();extendedRadianceSrv_.Reset();extendedWorkSrv_.Reset();extendedStateSrv_.Reset();extendedSampleStateSrv_.Reset();
    extendedMap_.Reset();extendedRadiance_.Reset();extendedWork_.Reset();extendedState_.Reset();extendedSampleState_.Reset();
    extendedUav_.Reset();extendedShader_.Reset();extendedConfigured_=false;extendedAreaPolicy_=false;
}
namespace {
uint64_t extendedGpuCap(ID3D11Device* device){
    ComPtr<IDXGIDevice> dxgi;ComPtr<IDXGIAdapter> adapter;ComPtr<IDXGIAdapter3> adapter3;
    if(!device||FAILED(device->QueryInterface(IID_PPV_ARGS(dxgi.GetAddressOf())))||
       FAILED(dxgi->GetAdapter(adapter.GetAddressOf()))||FAILED(adapter.As(&adapter3)))return lumatrace2::unknownGpuLimit;
    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
    if(FAILED(adapter3->QueryVideoMemoryInfo(0,DXGI_MEMORY_SEGMENT_GROUP_LOCAL,&info)))return lumatrace2::unknownGpuLimit;
    return lumatrace2::gpuCap(info.Budget>info.CurrentUsage?info.Budget-info.CurrentUsage:0u);
}
}
bool Compute::fallbackExtended(ID3D11Device* device,ID3D11DeviceContext* context,bool areaPolicy,const wchar_t* reason,std::wstring& error){
    if(context){ID3D11ShaderResourceView* clear[6]{};context->PSSetShaderResources(30,6,clear);}
    resetExtended();extendedConfigured_=true;extendedAreaPolicy_=areaPolicy;
    // Sticky until scene/device reset or deliberate user toggle; no retry storm.
    OutputDebugStringW(reason);OutputDebugStringW(L" — LT2 disabled; LT1 fallback.\n");
    if(!device||FAILED(device->GetDeviceRemovedReason())){error=reason;return false;}
    return true;
}
bool Compute::configureExtended(ID3D11Device* device,const Scene& scene,const LumaTraceBvh4& bvh,const LumaTraceCpuScene& cpu,
                                bool enabled,bool areaPolicy,std::wstring& error){
    if(!enabled){if(extendedConfigured_)resetExtended();return true;}
    if(extendedConfigured_&&extendedAreaPolicy_==areaPolicy)return true;
    resetExtended();extendedAreaPolicy_=areaPolicy;
    auto fail=[&](const wchar_t* reason){return fallbackExtended(device,nullptr,areaPolicy,reason,error);};
    const uint64_t gpuBudget=extendedGpuCap(device);
    try {
        if(!extendedPlan_.build(scene,cpu,areaPolicy,bvh.nodes.size(),gpuBudget)||!extendedPlan_.validateLayout())
            return fail(L"LumaTrace2: invalid layout, numeric input or CPU budget exceeded.");
        if(!extendedPlan_.valid.empty()&&!adaptiveBoundsPrepared_){
            adaptiveBounds_=lumatrace_adaptive::prepare(scene,cpu);adaptiveBoundsPrepared_=true;
        }
        if(!extendedPlan_.valid.empty()&&!lumatrace2::checkTraversalCapacity(bvh,cpu))
            return fail(L"LumaTrace2: invalid BVH4 or 60-entry stack exceeded.");
    }catch(const std::bad_alloc&){return fail(L"LumaTrace2: CPU allocation failed.");}
     catch(const std::length_error&){return fail(L"LumaTrace2: CPU vector limit exceeded.");}
    if(extendedPlan_.valid.empty()){extendedConfigured_=true;return true;}
    if(!lumatrace2::gpuFits(extendedPlan_.map.size(),extendedPlan_.states.size(),extendedPlan_.valid.size(),gpuBudget))
        return fail(L"LumaTrace2: GPU memory budget exceeded.");
    if(!allocateExtendedResources(device))return fail(L"LumaTrace2: GPU allocation or extension shader failed.");
    extendedConfigured_=true;return true;
}
bool Compute::dispatchExtended(ID3D11DeviceContext* context,ID3D11ShaderResourceView* vertices,
                               ID3D11ShaderResourceView* indices,V eye,std::wstring& error,const lumatrace2::ScreenView* screen){
    if(!extendedReady())return true;
    auto fail=[&](const wchar_t* reason){
        ComPtr<ID3D11Device> device;if(context)context->GetDevice(device.GetAddressOf());
        return fallbackExtended(device.Get(),context,extendedAreaPolicy_,reason,error);
    };
    if(!context||!vertices||!lumatrace2::finitePosition(eye))return fail(L"LumaTrace2: invalid dispatch input.");
    const uint32_t limit=extendedWorkBudget();
    if(extendedParams_.counts[3]>lumatrace_adaptive::maxLocalLights)return fail(L"LumaTrace2: light count overflow.");
    for(uint32_t i=0;i<extendedParams_.counts[3];++i)
        for(unsigned k=0;k<4;++k)if(!std::isfinite(extendedParams_.lights[i][k])||!std::isfinite(extendedParams_.colors[i][k])||!std::isfinite(extendedParams_.cones[i][k]))
            return fail(L"LumaTrace2: nonfinite light parameters.");
    try {
        extendedPlan_.schedule(eye,lightGeneration_,limit,adaptiveEnabled_?&zeroMask_:nullptr,screen);
    }catch(const std::bad_alloc&){return fail(L"LumaTrace2: scheduling allocation failed.");}
     catch(const std::length_error&){return fail(L"LumaTrace2: scheduling vector limit exceeded.");}
    if(!extendedPlan_.validUpload())return fail(L"LumaTrace2: invalid upload bounds.");
    if(!extendedPlan_.stateDirty&&extendedPlan_.work.empty())return true;
    ID3D11ShaderResourceView* none[6]{};context->PSSetShaderResources(30,6,none);
    if(!extendedPlan_.work.empty()&&!submitExtendedWork(context,vertices,indices,error)){
        error.clear();return fail(L"LumaTrace2: work submission failed.");
    }
    publishExtendedState(context);
    return true;
}

// Resource setup, scheduling, GPU dispatch and publication are separate phases.
bool Compute::allocateExtendedResources(ID3D11Device* device){
    if(extendedPlan_.map.size()>lumatrace2::maxTriangles||extendedPlan_.valid.size()>size_t(lumatrace2::maxTriangles)*3u||
       extendedPlan_.states.size()!=extendedPlan_.candidates.size()||extendedPlan_.sampleStates.size()!=extendedPlan_.valid.size())return false;
    const UINT samples=UINT(extendedPlan_.valid.size()),triangles=UINT(extendedPlan_.map.size());
    if(!makeStructuredBuffer(device,extendedPlan_.map.data(),triangles,4,D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_IMMUTABLE,extendedMap_)||
       !makeStructuredBuffer(device,extendedPlan_.states.data(),extendedPlan_.states.size(),sizeof(lumatrace2::RasterState),D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_IMMUTABLE,extendedState_)||
       !makeStructuredBuffer(device,extendedPlan_.sampleStates.data(),samples,4,D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_DEFAULT,extendedSampleState_)||
       !makeStructuredBuffer(device,nullptr,samples,16,D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS,D3D11_USAGE_DEFAULT,extendedRadiance_)||
       !makeStructuredBuffer(device,nullptr,lumatrace2::budget,sizeof(lumatrace2::Work),D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_DEFAULT,extendedWork_)||
       !makeSrv(device,extendedMap_.Get(),triangles,extendedMapSrv_)||
       !makeSrv(device,extendedState_.Get(),UINT(extendedPlan_.states.size()),extendedStateSrv_)||
       !makeSrv(device,extendedSampleState_.Get(),samples,extendedSampleStateSrv_)||
       !makeSrv(device,extendedRadiance_.Get(),samples,extendedRadianceSrv_)||
       !makeSrv(device,extendedWork_.Get(),lumatrace2::budget,extendedWorkSrv_))return false;
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};ud.Format=DXGI_FORMAT_UNKNOWN;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;ud.Buffer.NumElements=samples;
    if(FAILED(device->CreateUnorderedAccessView(extendedRadiance_.Get(),&ud,&extendedUav_)))return false;
    ComPtr<ID3DBlob> code,diagnostics;
    if(FAILED(m3d::dx11::compileCached(lumatrace_detail::kComputeShader,sizeof(lumatrace_detail::kComputeShader)-1,
            "m3d_lumatrace2",nullptr,nullptr,"CSShadeSelectedPoints","cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&diagnostics)))return false;
    if(FAILED(device->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&extendedShader_)))return false;
    return true;
}
uint32_t Compute::extendedWorkBudget(){
    uint32_t limit=lumatrace2::defaultBudget;
    if(const char* value=std::getenv("M3D_V17_LUMATRACE2_BUDGET")){
        char* end=nullptr;const long parsed=std::strtol(value,&end,10);
        if(end!=value&&*end=='\0'&&parsed>=64&&parsed<=long(lumatrace2::budget))limit=uint32_t(parsed);
    }
    return limit;
}
bool Compute::submitExtendedWork(ID3D11DeviceContext* context,ID3D11ShaderResourceView* vertices,
                                 ID3D11ShaderResourceView* indices,std::wstring& error){
        if(extendedPlan_.work.size()>lumatrace2::budget){error=L"LumaTrace2 : dépassement du buffer de travail.";return false;}
        Params p=extendedParams_;p.geometryLayout[2]=uint32_t(extendedPlan_.work.size());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if(FAILED(context->Map(paramsBuffer_.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&mapped))){
            // A failed submission must not publish CPU-marked valid samples.
            error=L"Upload constantes LumaTrace2 impossible.";return false;
        }
        std::memcpy(mapped.pData,&p,sizeof(p));context->Unmap(paramsBuffer_.Get(),0);
        D3D11_BOX range{};range.right=UINT(extendedPlan_.work.size()*sizeof(lumatrace2::Work));range.bottom=range.back=1;
        context->UpdateSubresource(extendedWork_.Get(),0,&range,extendedPlan_.work.data(),0,0);
        ID3D11Buffer* constants[]={paramsBuffer_.Get()};
        ID3D11ShaderResourceView* srvs[10]={vertices,orderSrv_.Get(),bvhSrv_.Get(),nullptr,nullptr,nullptr,nullptr,indices,extendedWorkSrv_.Get(),p.geometryLayout[3]?lightIndexSrv_.Get():nullptr};
        ID3D11UnorderedAccessView* uavs[]={extendedUav_.Get()};
        context->CSSetShader(extendedShader_.Get(),nullptr,0);context->CSSetConstantBuffers(0,1,constants);
        context->CSSetShaderResources(0,10,srvs);ID3D11ShaderResourceView* ray=sharedRaySrv_.Get();context->CSSetShaderResources(15,1,&ray);context->CSSetUnorderedAccessViews(3,1,uavs,nullptr);
        context->Dispatch((UINT(extendedPlan_.work.size())+63)/64,1,1);
        ID3D11ShaderResourceView* clear[10]{};ID3D11UnorderedAccessView* clearU=nullptr;
        context->CSSetUnorderedAccessViews(3,1,&clearU,nullptr);context->CSSetShaderResources(0,10,clear);ID3D11ShaderResourceView* noRay=nullptr;context->CSSetShaderResources(15,1,&noRay);context->CSSetShader(nullptr,nullptr,0);
    return true;
}
void Compute::publishExtendedState(ID3D11DeviceContext* context){
    if(extendedPlan_.stateDirty){
        const uint32_t begin=extendedPlan_.dirtyBegin,end=extendedPlan_.dirtyEnd;
        D3D11_BOX range{};range.left=begin*4u;range.right=end*4u;range.bottom=range.back=1;
        context->UpdateSubresource(extendedSampleState_.Get(),0,&range,extendedPlan_.sampleStates.data()+begin,0,0);
        extendedPlan_.clearDirty();
    }
}
