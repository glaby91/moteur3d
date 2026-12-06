#version 450

// Escargot 008C resident projected-geometry vertex stage.
// Set 0 is the existing V17 Vulkan scene descriptor set.
// Set 1 belongs exclusively to the optional Z-Escargot-SPIR-V module.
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

layout(set=1,binding=0,std430) readonly buffer ResidentSource {
    uint words[];
} sourceGeometry;

layout(set=1,binding=1,std430) readonly buffer ResidentBlockBuffer {
    uvec2 blocks[];
} residentBlocks;
layout(set=1,binding=2) uniform sampler2D shadowMap;

layout(push_constant) uniform OpticalPass {
    vec4 plane;
    float planeSign;
    uint blockBase;
    uvec2 padding;
    vec4 screenRect;
    vec4 viewport;
} passData;

layout(location=0) out vec2 sourceUv;
layout(location=1) out vec3 sourceNormal;
layout(location=2) out vec3 sourceWorld;
layout(location=3) flat out uint sourceMaterial;
layout(location=4) out float sourceAlpha;
layout(location=5) out float receiverPlaneDistance;
layout(location=6) out float sourceIllumination;

void main() {
    uint vertex = uint(gl_VertexIndex);
    uint blockIndex = passData.blockBase + uint(gl_InstanceIndex);
    uvec2 block = residentBlocks.blocks[blockIndex];
    uint triangleInBlock = vertex / 3u;

    if (triangleInBlock >= block.y) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        sourceUv = vec2(0.0);
        sourceNormal = vec3(0.0, 1.0, 0.0);
        sourceWorld = vec3(0.0);
        sourceMaterial = 0u;
        sourceAlpha = 0.0;
        receiverPlaneDistance = -1.0;
        sourceIllumination = 0.0;
        return;
    }

    uint sourceVertex = (block.x + triangleInBlock) * 3u + vertex % 3u;
    uint word = sourceVertex * 10u;
    vec3 position = uintBitsToFloat(uvec3(
        sourceGeometry.words[word + 0u],
        sourceGeometry.words[word + 1u],
        sourceGeometry.words[word + 2u]));
    vec3 normal = uintBitsToFloat(uvec3(
        sourceGeometry.words[word + 3u],
        sourceGeometry.words[word + 4u],
        sourceGeometry.words[word + 5u]));
    vec2 uv = uintBitsToFloat(uvec2(
        sourceGeometry.words[word + 6u],
        sourceGeometry.words[word + 7u]));
    uint material = sourceGeometry.words[word + 8u];
    float alpha = uintBitsToFloat(sourceGeometry.words[word + 9u]);

    float signedDistance = dot(position, passData.plane.xyz) - passData.plane.w;
    vec3 reflectedPosition = position - 2.0 * signedDistance * passData.plane.xyz;
    vec3 q = reflectedPosition - f.eye.xyz;
    float z = dot(q, f.forward.xyz);
    float nearPlane = f.up.w;
    float farPlane = f.eye.w;
    float depth = (farPlane / (farPlane - nearPlane)) * z -
                  (farPlane * nearPlane) / (farPlane - nearPlane);

    // Match the validated DX11 008B vertex-light and single-tap shadow policy.
    float shadow = 1.0;
    float shadowSize = f.shadowUp.w;
    float shadowWidth = f.shadowDirection.w;
    float shadowSpan = f.shadowBase.w;
    if (shadowSize > 0.0 && shadowWidth > 0.0 && shadowSpan > 0.0) {
        vec3 delta = position - f.shadowBase.xyz;
        float shadowScale = shadowSize / (2.0 * shadowSpan);
        ivec2 coord = ivec2(floor(vec2(
            dot(delta, f.shadowRight.xyz),
            dot(delta, f.shadowUp.xyz)) * shadowScale +
            vec2(shadowWidth, shadowSize) * 0.5));
        ivec2 dimensions = textureSize(shadowMap, 0);
        if (all(greaterThanEqual(coord, ivec2(0))) &&
            all(lessThan(coord, dimensions))) {
            float receiverDepth = f.shadowRight.w -
                                  dot(delta, f.shadowDirection.xyz);
            float storedDepth = texelFetch(shadowMap, coord, 0).r *
                                f.shadowDualUp.w;
            shadow = receiverDepth <= storedDepth + 0.045 ? 1.0 : 0.22;
        }
    }
    float daylight = clamp(f.sun.w, 0.0, 1.0);
    float direct = clamp(dot(normalize(normal), normalize(f.sun.xyz)), 0.0, 1.0);
    float illumination = 0.16 + 0.34 * daylight +
                         0.50 * daylight * direct * shadow;

    // Keep V17 Vulkan's positive-height viewport convention and the same
    // full-frame projection as DX11. The receiver footprint is clipped by a
    // matching per-range scissor; remapping it to fill the target shifts the
    // reflected image within the receiver.
    vec2 ndc = vec2(
        dot(q, f.right.xyz) / max(f.right.w, 0.0001),
        -dot(q, f.up.xyz) * f.forward.w / max(f.right.w, 0.0001));
    gl_Position = vec4(ndc, depth, z);

    sourceUv = uv;
    sourceNormal = normal;
    sourceWorld = position;
    sourceMaterial = min(material, 255u);
    sourceAlpha = alpha;
    receiverPlaneDistance = passData.planeSign * signedDistance - 0.0001;
    sourceIllumination = illumination;
}
