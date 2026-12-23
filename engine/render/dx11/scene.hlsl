// Row vectors for camera projection. Instance attributes are explicit affine rows.
cbuffer Frame : register(b0) {
    row_major float4x4 viewProjection;
    row_major float4x4 lightProjection;
    float4 eye;
    float4 sun;              // unit vector towards the sun, intensity
    float4 ambient;          // linear RGB radiance, shadow texel size or zero
    float4 sunColor;
    float4 rayRight;
    float4 rayUp;
    float4 rayForward;       // direction, exposure
};
cbuffer Surface : register(b1) {
    float4 base;
    float4 emission;
    float4 properties;       // metallic, roughness, transmission, albedo texture
};
Texture2D<float4> albedo : register(t0);
Texture2D<float> shadowDepth : register(t1);
SamplerState wrapSampler : register(s0);
SamplerComparisonState shadowSampler : register(s1);

struct Vertex {
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    float4 r0 : WORLD0;
    float4 r1 : WORLD1;
    float4 r2 : WORLD2;
    float4 n0 : NROW0;
    float4 n1 : NROW1;
    float4 n2 : NROW2;
};
struct Pixel {
    float4 position : SV_Position;
    float3 world : TEXCOORD0;
    float3 normal : TEXCOORD1;
    float2 uv : TEXCOORD2;
};
float4 placed(Vertex v) {
    float4 p = float4(v.position, 1);
    return float4(dot(v.r0, p), dot(v.r1, p), dot(v.r2, p), 1);
}
Pixel sceneVS(Vertex v) {
    Pixel o;
    float4 p = placed(v);
    o.position = mul(p, viewProjection);
    o.world = p.xyz;
    o.normal = float3(dot(v.n0.xyz, v.normal), dot(v.n1.xyz, v.normal), dot(v.n2.xyz, v.normal));
    o.uv = v.uv;
    return o;
}
struct ShadowPixel {
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};
ShadowPixel shadowVS(Vertex v) {
    ShadowPixel o;
    o.position = mul(placed(v), lightProjection);
    o.uv = v.uv;
    return o;
}
void shadowPS(ShadowPixel i) {
    clip(albedo.Sample(wrapSampler, i.uv).a - 0.4);
}
float visibility(float3 p) {
    if (ambient.w == 0) return 1;
    float3 q = mul(float4(p,1), lightProjection).xyz;
    float2 uv = q.xy * float2(0.5,-0.5) + 0.5;
    if (any(uv < 0) || any(uv > 1) || q.z < 0 || q.z > 1) return 1;
    float2 d = ambient.w * float2(0.50, 0.50);
    return 0.25 * (
        shadowDepth.SampleCmpLevelZero(shadowSampler, uv + d, q.z) +
        shadowDepth.SampleCmpLevelZero(shadowSampler, uv - d, q.z) +
        shadowDepth.SampleCmpLevelZero(shadowSampler, uv + float2(d.x,-d.y), q.z) +
        shadowDepth.SampleCmpLevelZero(shadowSampler, uv + float2(-d.x,d.y), q.z));
}
float3 sky(float3 dir) {
    float t = pow(saturate(dir.y), 0.55);
    float3 horizon = float3(0.82,0.89,0.99);
    float3 blue = lerp(horizon, float3(0.075,0.32,0.75), t);
    float s = saturate(dot(dir,sun.xyz));
    return blue + sunColor.rgb * sun.w * (0.13 * pow(s,22) + 3 * pow(s,1600));
}
float3 display(float3 radiance) {
    float3 x = max(0, radiance * rayForward.w);
    return pow(saturate((x * (1.45*x + 0.24)) / (x * (1.45*x + 0.63) + 0.29)), 1.0/2.2);
}
struct SkyPixel {
    float4 position : SV_Position;
    float3 ray : TEXCOORD;
};
SkyPixel skyVS(uint id : SV_VertexID) {
    SkyPixel o;
    float2 q = float2(id == 1 ? 3 : -1, id == 2 ? 3 : -1);
    o.position = float4(q,1,1);
    o.ray = rayForward.xyz + rayRight.xyz * q.x + rayUp.xyz * q.y;
    return o;
}
float4 skyPS(SkyPixel i) : SV_Target {
    return float4(display(sky(normalize(i.ray))),1);
}
float4 scenePS(Pixel i) : SV_Target {
    float4 color = base;
    // The source's albedo images already contain the material colour.
    if (properties.w > 0) color = albedo.Sample(wrapSampler, i.uv);
    clip(color.a - 0.4);
    float3 V = normalize(eye.xyz - i.world);
    float3 N = normalize(i.normal);
    if (dot(N,V) < 0) N = -N;
    float3 L = sun.xyz;
    float3 H = normalize(L + V);
    float nl = saturate(dot(N,L));
    float nv = saturate(dot(N,V));
    float metal = properties.x;
    float rough = properties.y;
    float trans = properties.z;
    float3 f0 = lerp(0.04, color.rgb, metal);
    float3 fresnel = f0 + (1 - f0) * pow(1 - nv, 5);
    float3 direct = sunColor.rgb * (sun.w * nl * visibility(i.world + N * 0.016));
    float3 diffuse = color.rgb * (1 - metal) *
        (ambient.rgb * (0.72 + 0.28*N.y) + direct * 0.31831);
    float3 reflected = reflect(-V,N);
    // Analytic outdoor environment for this raster pass.
    float3 env = lerp(float3(0.19,0.165,0.14), sky(reflected), smoothstep(-0.025,0.035,reflected.y));
    float gloss = 1 - rough;
    float3 specular = env * fresnel * gloss * gloss;
    specular += direct * f0 * pow(saturate(dot(N,H)), 4 + 248*gloss*gloss) * gloss;
    float3 lit = diffuse + specular + emission.rgb * emission.a;
    float opacity = trans < 0.05 ? 1 : saturate(1 - trans + 0.1 + 0.44 * pow(1 - nv, 4));
    return float4(display(lit), opacity * base.a);
}
