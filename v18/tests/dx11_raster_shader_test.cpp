#include "m3d_directx11_raster_shader.h"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdio>
#include <string>
#include <utility>

int main() {
    using namespace m3d::dx11::shaders::raster;
    const std::string source = std::string(kShader) + kShadow005Continuation+kShadow005ContinuationB +
        kEscargotGpuShader + kShaderAfterEscargot+kShaderAfterEscargotB + kShaderPart2+kShaderPart2B;
    const char* prefixes[] = {
        "", "#define CSE_RASTER_ARITHMETIC_045 1\n",
        "#define CSE_LT25_PCF_013 1\n",
        "#define CSE_LT2_LIGHT_002 1\n#define CSE_LT2_TEXTURE_002 1\n",
        "#define CSE_ZFLOW_RASTER_027 1\n",
        "#define CSE_RASTER_ZERO_LIGHT_050 1\n",
        "#define CSE_RASTER_ZERO_LIGHT_050 1\n#define CSE_RASTER_ARITHMETIC_045 1\n"
    };
    for (const char* prefix : prefixes) {
        const std::string shader = prefix + source;
        for (const auto& entry : {std::pair{"VSMain", "vs_4_0"},
                                  std::pair{"VSLumaMain", "vs_4_0"},
                                  std::pair{"VSInstanceLumaMain", "vs_4_0"},
                                  std::pair{"PSMain", "ps_4_0"}}) {
            Microsoft::WRL::ComPtr<ID3DBlob> code, errors;
            const HRESULT result = D3DCompile(shader.data(), shader.size(), "warp_raster_test",
                nullptr, nullptr, entry.first, entry.second, D3DCOMPILE_OPTIMIZATION_LEVEL3,
                0, &code, &errors);
            if (FAILED(result)) {
                if (errors) std::fprintf(stderr, "%.*s", int(errors->GetBufferSize()),
                                          static_cast<const char*>(errors->GetBufferPointer()));
                return 1;
            }
        }
    }
    return 0;
}
