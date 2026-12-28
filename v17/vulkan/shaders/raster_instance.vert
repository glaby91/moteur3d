#version 450
// Vulkan 1.0 native raster backend: world -> clip follows V17 camera exactly.
layout(location=0) in vec3 inPosition;
layout(location=1) in vec3 inNormal;
layout(location=2) in vec2 inUV;
layout(location=3) in uint inMaterial;
#ifdef CSE_Z_ESCARGOT_SPIRV
layout(location=4) in uint inReceiver;
#endif
layout(set=0,binding=0,std140) uniform Frame {
 vec4 eye,forward,right,up,sun,sky;
 vec4 shadowBase,shadowRight,shadowUp,shadowDirection,shadowDualRight,shadowDualUp;
 vec4 material[256], emission[256];
 vec4 lightPos[64],lightRgb[64],lightCone[64];
 vec4 misc;
 vec4 textureDetail[256];
 vec4 skyZenith,skyHorizon,skyWind,skyViewport;
 vec4 giOrigin,giInvSpan,giInfo;
} f;
layout(location=4) in vec4 w0;
layout(location=5) in vec4 w1;
layout(location=6) in vec4 w2;
layout(location=7) in vec4 n0;
layout(location=8) in vec4 n1;
layout(location=9) in vec4 n2;
layout(location=0) out vec2 uv;
layout(location=1) out vec3 normal;
layout(location=2) out vec3 world;
layout(location=3) flat out uint material;
#ifdef CSE_Z_ESCARGOT_SPIRV
layout(location=4) flat out uint receiverId;
#endif
void main() {
 vec4 p=vec4(inPosition,1.0);
 vec3 worldPosition=vec3(dot(w0,p),dot(w1,p),dot(w2,p));
 vec3 worldNormal=vec3(dot(n0.xyz,inNormal),dot(n1.xyz,inNormal),dot(n2.xyz,inNormal));
 vec3 q=worldPosition-f.eye.xyz;
 float z=dot(q,f.forward.xyz);
 float safeZ=max(z,0.08);
 // Vulkan positive-height viewport: Y convention is opposite DX11.
 gl_Position=vec4(dot(q,f.right.xyz)/max(0.001,f.right.w),
                 -dot(q,f.up.xyz)*f.forward.w/max(0.001,f.right.w),
                 f.eye.w/(f.eye.w-f.up.w)*z - f.eye.w*f.up.w/(f.eye.w-f.up.w),
                 z);
 normal=worldNormal; uv=inUV;world=worldPosition;material=min(inMaterial,255u);
#ifdef CSE_Z_ESCARGOT_SPIRV
 receiverId=inReceiver;
#endif
}
