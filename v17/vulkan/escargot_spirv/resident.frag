#version 450

// Escargot 008B projected layer shading. Set 0 is the existing V17 Vulkan
// scene descriptor set; module buffers live in the additional set 1.
layout(location=0) in vec2 sourceUv;
layout(location=1) in vec3 sourceNormal;
layout(location=2) in vec3 sourceWorld;
layout(location=3) flat in uint sourceMaterial;
layout(location=4) in float sourceAlpha;
layout(location=5) in float receiverPlaneDistance;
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
layout(set=0,binding=3) uniform sampler2D shadowMap;
layout(set=0,binding=4) uniform sampler2DArray preservedAlbedo;

float opticalShadow(vec3 worldPosition) {
    float shadowSize = f.shadowUp.w;
    float shadowWidth = f.shadowDirection.w;
    float shadowSpan = f.shadowBase.w;
    if (shadowSize <= 0.0 || shadowWidth <= 0.0 || shadowSpan <= 0.0)
        return 1.0;

    vec3 delta = worldPosition - f.shadowBase.xyz;
    float scale = shadowSize / (2.0 * shadowSpan);
    vec2 projected = vec2(
        dot(delta, f.shadowRight.xyz),
        dot(delta, f.shadowUp.xyz)) * scale +
        vec2(shadowWidth, shadowSize) * 0.5;
    ivec2 coord = ivec2(floor(projected));
    ivec2 dimensions = textureSize(shadowMap, 0);
    if (any(lessThan(coord, ivec2(0))) ||
        any(greaterThanEqual(coord, dimensions)))
        return 1.0;

    float receiverDepth = f.shadowRight.w -
                         dot(delta, f.shadowDirection.xyz);
    float storedDepth = texelFetch(shadowMap, coord, 0).r *
                        f.shadowDualUp.w;
    return receiverDepth <= storedDepth + 0.045 ? 1.0 : 0.22;
}

void main() {
    if (receiverPlaneDistance < 0.0)
        discard;

    uint material = min(sourceMaterial, 255u);
    float protectedLayer = f.textureDetail[material].x;
    vec3 baseColor;
    if (protectedLayer >= 0.0) {
        baseColor = texture(preservedAlbedo,
            vec3(clamp(sourceUv, vec2(0.0), vec2(1.0)), protectedLayer)).rgb;
    } else {
        baseColor = texture(albedo, vec3(sourceUv, float(material))).rgb;
    }

    float daylight = clamp(f.sun.w, 0.0, 1.0);
    float shadow = opticalShadow(sourceWorld);
    float direct = max(dot(normalize(sourceNormal), normalize(f.sun.xyz)), 0.0);
    float illumination = 0.16 + 0.34 * daylight +
                         0.50 * daylight * direct * shadow;
    vec4 materialEmission = f.emission[material];
    vec3 color = baseColor * max(illumination, 0.0) +
                 materialEmission.rgb * max(materialEmission.a, 0.0);
    opticalColor = vec4(color, clamp(sourceAlpha, 0.0, 1.0));
}
