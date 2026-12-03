#version 450
// Matches the DX11 projected optical material/albedo contribution.
layout(location=0) in vec2 uv;
layout(location=1) in float illumination;
layout(location=2) in float opacity;
layout(location=3) flat in uint material;
layout(location=4) in float planeDistance;
layout(location=0) out vec4 result;
layout(set=0,binding=0,std140) uniform Frame {
 vec4 eye,forward,right,up,sun,sky;
 vec4 shadowBase,shadowRight,shadowUp,shadowDirection,shadowDualRight,shadowDualUp;
 vec4 materialProps[256],emission[256];
 vec4 lightPos[64],lightRgb[64],lightCone[64];
 vec4 misc;
 vec4 textureDetail[256];
} f;
layout(set=0,binding=1) uniform sampler2DArray albedo;
layout(set=0,binding=4) uniform sampler2DArray preservedAlbedo;
void main(){
 if(planeDistance<0.0)discard;
 uint m=min(material,255u);
 float protectedLayer=f.textureDetail[m].x;
 vec3 base=protectedLayer>=0.0
     ?texture(preservedAlbedo,vec3(uv,protectedLayer)).rgb
     :texture(albedo,vec3(uv,float(m))).rgb;
 vec3 color=base*max(illumination,0.0)+
     f.emission[m].rgb*max(f.emission[m].a,0.0);
 result=vec4(color,clamp(opacity,0.0,1.0));
}
