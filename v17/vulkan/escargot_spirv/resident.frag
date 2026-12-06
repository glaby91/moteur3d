#version 450

// Escargot 008C projected layer shading with mip-filtered protected materials. Set 0 is the existing V17 Vulkan
// scene descriptor set; module buffers live in the additional set 1.
layout(location=0) in vec2 sourceUv;
layout(location=1) in vec3 sourceNormal;
layout(location=2) in vec3 sourceWorld;
layout(location=3) flat in uint sourceMaterial;
layout(location=4) in float sourceAlpha;
layout(location=5) in float receiverPlaneDistance;
layout(location=6) in float sourceIllumination;
layout(location=0) out vec4 opticalColor;

layout(set=0,binding=0,std140) uniform Frame {
    vec4 eye,forward,right,up,sun,sky;
    vec4 shadowBase,shadowRight,shadowUp,shadowDirection,shadowDualRight,shadowDualUp;
    vec4 materialProps[256],emission[256];
    vec4 lightPos[64],lightRgb[64],lightCone[64];
    vec4 misc;
    vec4 textureDetail[256];
    vec4 skyZenith,skyHorizon,skyWind,skyViewport;
    vec4 giOrigin,giInvSpan,giInfo;
    vec4 atmosphereInfo,fogPos[4],fogRgb[4],fogCone[4];
    vec4 shadowGlobal;
} f;

layout(set=0,binding=1) uniform sampler2DArray albedo;
layout(set=0,binding=4) uniform sampler2DArray preservedAlbedo;
layout(set=1,binding=9) uniform sampler2DArray opticalProtectedAlbedo;

void main() {
    if (receiverPlaneDistance < 0.0)
        discard;

    uint material = min(sourceMaterial, 255u);
    float protectedLayer = f.textureDetail[material].x;
    vec3 baseColor;
    if (protectedLayer >= 0.0) {
        baseColor = texture(opticalProtectedAlbedo,
            vec3(clamp(sourceUv, vec2(0.0), vec2(1.0)), protectedLayer)).rgb;
    } else {
        baseColor = texture(albedo, vec3(sourceUv, float(material))).rgb;
    }

    vec4 materialEmission = f.emission[material];
    vec3 color = baseColor * max(sourceIllumination, 0.0) +
                 materialEmission.rgb * max(materialEmission.a, 0.0);
    opticalColor = vec4(color, clamp(sourceAlpha, 0.0, 1.0));
}
