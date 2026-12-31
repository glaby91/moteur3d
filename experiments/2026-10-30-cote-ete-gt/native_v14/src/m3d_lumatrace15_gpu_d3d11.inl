// Included by m3d_lumatrace_gpu_d3d11.cpp inside m3d::lumatrace_gpu.
// Isolated V15 resource lifetime. All failures leave the original LT1 path
// available; the campaign rejects a fallback explicitly.
void Compute::resetSurface() noexcept {
    surfacePlan_=lumatrace15::Plan{};
    surfaceMap_.Reset();surfaceCharts_.Reset();surfaceJobs_.Reset();surfaceVisibility_.Reset();surfaceAtlas_.Reset();
    surfaceMapSrv_.Reset();surfaceChartsSrv_.Reset();surfaceJobsSrv_.Reset();surfaceVisibilitySrv_.Reset();surfaceAtlasSrv_.Reset();
    surfaceVisibilityUav_.Reset();surfaceAtlasUav_.Reset();surfaceVisShader_.Reset();surfaceAtlasShader_.Reset();
    surfaceConfigured_=surfaceCacheValid_=surfaceUpdated_=surfaceVisibilityUpdated_=false;
    surfaceRefitPending_=false;
    surfacePreviousCharts_={};surfacePreviousJobs_={};
    surfaceVertexKey_=surfaceIndexKey_=surfaceRayKey_=nullptr;
    radianceCacheValid_=probeCacheValid_=false;
}
bool Compute::configureSurface(ID3D11Device* device,const Scene& scene,const LumaTraceCpuScene& cpu,
                               const LumaTraceBvh4& bvh,bool enabled,std::wstring& error){
    if(!enabled){if(surfaceConfigured_)resetSurface();return true;}
    if(surfaceConfigured_)return true;
    cse::warp::profile::Scope profileTiming(cse::warp::profile::Stage::LtSurfacePlan);
    m3d::dx11::StartupTimer startupTiming("lt2_v15_chart_plan_and_atlas");
    resetSurface();
    auto fallback=[&](const wchar_t* reason){
        resetSurface();surfaceConfigured_=true;
        OutputDebugStringW(reason);OutputDebugStringW(L" -- LT1 fallback.\n");
        if(!device||FAILED(device->GetDeviceRemovedReason())){error=reason;return false;}
        return true;
    };
    try {
        if(!lumatrace2::checkTraversalCapacity(bvh,cpu)||
           !surfacePlan_.build(scene,cpu,extendedGpuCap(device)))
            return fallback(L"LT2 V15: no supported charts or budget/topology validation failed");
        if(!adaptiveBoundsPrepared_){adaptiveBounds_=lumatrace_adaptive::prepare(scene,cpu);adaptiveBoundsPrepared_=true;}
    }catch(const std::bad_alloc&){return fallback(L"LT2 V15: CPU allocation failed");}
     catch(const std::length_error&){return fallback(L"LT2 V15: CPU resource limit");}
    if(!device)return fallback(L"LT2 V15: no device");
    const UINT charts=UINT(surfacePlan_.charts.size());
    std::vector<uint32_t> packed;
    try { packed=lumatrace15::packChartMap(surfacePlan_.map); }
    catch(const std::bad_alloc&){return fallback(L"LT2 V15: packed map allocation failed");}
    catch(const std::length_error&){return fallback(L"LT2 V15: packed map limit");}
    const UINT words=UINT(packed.size());
    if(!makeStructuredBuffer(device,packed.data(),words,4,D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_IMMUTABLE,surfaceMap_)||
       !makeStructuredBuffer(device,nullptr,charts,sizeof(lumatrace15::ChartGPU),D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_DEFAULT,surfaceCharts_)||
       !makeStructuredBuffer(device,nullptr,lumatrace15::maxJobs,sizeof(lumatrace15::JobGPU),D3D11_BIND_SHADER_RESOURCE,D3D11_USAGE_DEFAULT,surfaceJobs_)||
       !makeStructuredBuffer(device,nullptr,lumatrace15::maxVisibility,4,D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS,D3D11_USAGE_DEFAULT,surfaceVisibility_)||
       !makeSrv(device,surfaceMap_.Get(),words,surfaceMapSrv_)||
       !makeSrv(device,surfaceCharts_.Get(),charts,surfaceChartsSrv_)||
       !makeSrv(device,surfaceJobs_.Get(),lumatrace15::maxJobs,surfaceJobsSrv_)||
       !makeSrv(device,surfaceVisibility_.Get(),lumatrace15::maxVisibility,surfaceVisibilitySrv_))
        return fallback(L"LT2 V15: allocation of shared chart buffers failed");
    D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};ud.Format=DXGI_FORMAT_UNKNOWN;ud.ViewDimension=D3D11_UAV_DIMENSION_BUFFER;
    ud.Buffer.NumElements=lumatrace15::maxVisibility;
    if(FAILED(device->CreateUnorderedAccessView(surfaceVisibility_.Get(),&ud,&surfaceVisibilityUav_)))
        return fallback(L"LT2 V15: visibility UAV creation failed");
    D3D11_TEXTURE2D_DESC td{};td.Width=td.Height=lumatrace15::side;td.MipLevels=1;td.ArraySize=charts;
    td.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;td.SampleDesc.Count=1;td.Usage=D3D11_USAGE_DEFAULT;
    td.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_UNORDERED_ACCESS;
    D3D11_SHADER_RESOURCE_VIEW_DESC atlasView{};atlasView.Format=td.Format;atlasView.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
    atlasView.Texture2DArray.MipLevels=1;atlasView.Texture2DArray.ArraySize=charts;
    D3D11_UNORDERED_ACCESS_VIEW_DESC atlasWrite{};atlasWrite.Format=td.Format;atlasWrite.ViewDimension=D3D11_UAV_DIMENSION_TEXTURE2DARRAY;
    atlasWrite.Texture2DArray.ArraySize=charts;
    if(FAILED(device->CreateTexture2D(&td,nullptr,&surfaceAtlas_))||
       FAILED(device->CreateShaderResourceView(surfaceAtlas_.Get(),&atlasView,&surfaceAtlasSrv_))||
       FAILED(device->CreateUnorderedAccessView(surfaceAtlas_.Get(),&atlasWrite,&surfaceAtlasUav_)))
        return fallback(L"LT2 V15: atlas allocation failed");
    auto compile=[&](const char* entry,ComPtr<ID3D11ComputeShader>& out){
        ComPtr<ID3DBlob> code,diag;
        HRESULT hr=m3d::dx11::compileCached(lumatrace_detail::computeShaderSource(rayShaderVariant_).data(),lumatrace_detail::computeShaderSource(rayShaderVariant_).size(),
            "m3d_lumatrace15_compute",nullptr,nullptr,entry,"cs_5_0",D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&code,&diag);
        if(FAILED(hr)){
            if(diag&&diag->GetBufferPointer())OutputDebugStringA(static_cast<const char*>(diag->GetBufferPointer()));
            return false;
        }
        return SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&out));
    };
    if(!compile("CSBuildSurfaceVisibility",surfaceVisShader_)||!compile("CSBuildSurfaceAtlas",surfaceAtlasShader_))
        return fallback(L"LT2 V15: compute shader compilation failed");
    surfaceConfigured_=true;
    return true;
}
bool Compute::dispatchSurface(ID3D11DeviceContext* context,ID3D11ShaderResourceView* vertices,ID3D11ShaderResourceView* indices,
                              const Scene& scene,const LumaTraceCpuScene* cpu,const LumaTraceBvh4* bvh,
                              Params& p,std::wstring& error){
    surfaceUpdated_=surfaceVisibilityUpdated_=false;
    if(!surfaceReady())return true;
    auto fallback=[&](const wchar_t* reason){
        if(context){ID3D11ShaderResourceView* clear[3]{};context->PSSetShaderResources(36,3,clear);}
        resetSurface();surfaceConfigured_=true;std::fill(std::begin(p.surfaceControls),std::end(p.surfaceControls),0u);
        OutputDebugStringW(reason);OutputDebugStringW(L" -- LT1 fallback.\n");
        ComPtr<ID3D11Device> device;if(context)context->GetDevice(device.GetAddressOf());
        if(!device||FAILED(device->GetDeviceRemovedReason())){error=reason;return false;}
        return true;
    };
    if(!context||!vertices||!cpu||!bvh)return fallback(L"LT2 V15: missing scene dispatch input");
    Params key{};key.counts[3]=p.counts[3];key.sunColor[3]=daylight;key.geometryLayout[0]=p.geometryLayout[0];
    std::memcpy(key.lights,p.lights,sizeof(p.lights));std::memcpy(key.colors,p.colors,sizeof(p.colors));std::memcpy(key.cones,p.cones,sizeof(p.cones));
    CacheKey sk{};std::memcpy(sk.data(),&key,sizeof(key));
    const bool sameResources=surfaceVertexKey_==vertices&&surfaceIndexKey_==indices&&surfaceRayKey_==sharedRaySrv_.Get();
    if(!surfaceCacheValid_||sk!=surfaceKey_||!sameResources){
        const bool reuse=m3d::lt25::profileOverride?m3d::lt25::profileOverride==25:[](){const char* v=std::getenv("CSE_WARP_LT25_OPT_SURFACE_REUSE");if(v)return std::strcmp(v,"0")!=0;const char* g=std::getenv("CSE_WARP_LT25_GLOBAL");return !g||std::strcmp(g,"0")!=0;}();
        const uint32_t oldVisibility=surfacePlan_.visibility;
        const bool sameGeometry=reuse&&(surfaceCacheValid_||surfaceRefitPending_)&&sameResources&&scene.gpuCacheIdentity&&scene.gpuCacheRevision&&
            cpu->sceneIdentity==scene.gpuCacheIdentity&&cpu->sceneRevision==scene.gpuCacheRevision&&
            std::memcmp(&key.lights,reinterpret_cast<const unsigned char*>(surfaceKey_.data())+offsetof(Params,lights),sizeof(key.lights))==0&&
            surfaceKey_[offsetof(Params,geometryLayout)/sizeof(uint32_t)]==key.geometryLayout[0];
        // Recycle both CPU vector allocations instead of copying the previous plan.
        if(reuse){surfacePreviousCharts_.swap(surfacePlan_.gpu);surfacePreviousJobs_.swap(surfacePlan_.jobs);}
        try {
            if(!surfacePlan_.schedule(scene,*cpu,*bvh,p,daylight))return fallback(L"LT2 V15: chart scheduling or ray budget rejected");
        }catch(const std::bad_alloc&){return fallback(L"LT2 V15: chart scheduling allocation failed");}
         catch(const std::length_error&){return fallback(L"LT2 V15: chart scheduling limit");}
        const auto equalBytes=[](const auto& a,const auto& b){
            return a.size()==b.size()&&(a.empty()||std::memcmp(a.data(),b.data(),a.size()*sizeof(a[0]))==0);
        };
        const bool visibilityReused=sameGeometry&&!surfacePlan_.visibilityGeometryChanged&&oldVisibility==surfacePlan_.visibility&&
            equalBytes(surfacePreviousCharts_,surfacePlan_.gpu)&&equalBytes(surfacePreviousJobs_,surfacePlan_.jobs);
        const bool atlasReused=visibilityReused&&sk==surfaceKey_;
        p.surfaceControls[0]=uint32_t(surfacePlan_.gpu.size());
        p.surfaceControls[1]=uint32_t(surfacePlan_.jobs.size());
        p.surfaceControls[2]=surfacePlan_.visibility;
        p.surfaceControls[3]=surfacePlan_.activeAtlasCount;
        // Last frame's atlas and metadata must be unbound before updating.
        ID3D11ShaderResourceView* clearPS[3]{};context->PSSetShaderResources(36,3,clearPS);
        if(!visibilityReused)context->UpdateSubresource(surfaceCharts_.Get(),0,nullptr,surfacePlan_.gpu.data(),0,0);
        if(!visibilityReused&&!surfacePlan_.jobs.empty()){
            D3D11_BOX box{0,0,0,UINT(surfacePlan_.jobs.size()*sizeof(lumatrace15::JobGPU)),1,1};
            context->UpdateSubresource(surfaceJobs_.Get(),0,&box,surfacePlan_.jobs.data(),0,0);
        }
        if(!uploadParams(context,p))
            return fallback(L"LT2 V15: constants upload failed");
        ID3D11Buffer* constants[]={paramsBuffer_.Get()};
        context->CSSetConstantBuffers(0,1,constants);
        ID3D11ShaderResourceView* srvs[15]={vertices,orderSrv_.Get(),bvhSrv_.Get(),nullptr,nullptr,nullptr,nullptr,indices,nullptr,nullptr,
            surfaceMapSrv_.Get(),surfaceChartsSrv_.Get(),surfaceJobsSrv_.Get(),nullptr,nullptr};
        context->CSSetShaderResources(0,15,srvs);
        ID3D11ShaderResourceView* ray=sharedRaySrv_.Get();context->CSSetShaderResources(15,1,&ray);bindRayInstances(context);
        ID3D11UnorderedAccessView* nullUav=nullptr;
        if(surfacePlan_.visibility&&!visibilityReused){
            ID3D11UnorderedAccessView* vis=surfaceVisibilityUav_.Get();
            context->CSSetUnorderedAccessViews(4,1,&vis,nullptr);
            context->CSSetShader(surfaceVisShader_.Get(),nullptr,0);
            uint32_t maxSide=0;
            for(const auto& job:surfacePlan_.jobs)maxSide=std::max(maxSide,job.info[2]);
            // Every job is still visited; only globally unused X groups disappear.
            context->Dispatch((maxSide*maxSide+63u)/64u,UINT(surfacePlan_.jobs.size()),1);
            surfaceVisibilityUpdated_=true;
            context->CSSetUnorderedAccessViews(4,1,&nullUav,nullptr);
        }
        if(!atlasReused) {
            ID3D11ShaderResourceView* visSrv=surfaceVisibilitySrv_.Get();context->CSSetShaderResources(13,1,&visSrv);
            ID3D11UnorderedAccessView* atlas=surfaceAtlasUav_.Get();context->CSSetUnorderedAccessViews(5,1,&atlas,nullptr);
            context->CSSetShader(surfaceAtlasShader_.Get(),nullptr,0);
            if(surfacePlan_.activeAtlasCount)context->Dispatch((lumatrace15::side*lumatrace15::side+63)/64,surfacePlan_.activeAtlasCount,1);
            context->CSSetUnorderedAccessViews(5,1,&nullUav,nullptr);
        }else surfaceReused_=true;
        ID3D11ShaderResourceView* clearCS[22]{};context->CSSetShaderResources(0,22,clearCS);
        context->CSSetShader(nullptr,nullptr,0);
        surfaceKey_=sk;surfaceVertexKey_=vertices;surfaceIndexKey_=indices;surfaceRayKey_=sharedRaySrv_.Get();
        surfaceCacheValid_=true;surfaceUpdated_=!atlasReused;surfaceRefitPending_=false;
    }else{
        surfaceReused_=true;
        p.surfaceControls[0]=uint32_t(surfacePlan_.gpu.size());
        p.surfaceControls[1]=uint32_t(surfacePlan_.jobs.size());
        p.surfaceControls[2]=surfacePlan_.visibility;
        p.surfaceControls[3]=surfacePlan_.activeAtlasCount;
    }
    return true;
}

