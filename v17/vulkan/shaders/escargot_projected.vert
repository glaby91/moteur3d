#version 450
// Vulkan port of DX11 Escargot's projected optical layer vertex stage.
layout(location=0) in vec4 inPosition;
layout(location=1) in vec4 inData; // UV, illumination, material
layout(location=2) in vec2 inExtra; // opacity, receiver-plane clip distance
layout(set=0,binding=0,std140) uniform Frame {
 vec4 eye,forward,right,up,sun,sky;
} f;
layout(location=0) out vec2 uv;
layout(location=1) out float illumination;
layout(location=2) out float opacity;
layout(location=3) flat out uint material;
layout(location=4) out float planeDistance;
void main(){
 vec3 q=inPosition.xyz-f.eye.xyz;
 float z=dot(q,f.forward.xyz);
 float tanHalf=max(.001,f.right.w);
 float farPlane=f.eye.w,nearPlane=f.up.w;
 gl_Position=vec4(dot(q,f.right.xyz)/tanHalf,
                 -dot(q,f.up.xyz)*f.forward.w/tanHalf,
                 (farPlane/(farPlane-nearPlane))*z-
                    (farPlane*nearPlane)/(farPlane-nearPlane),
                 z);
 uv=inData.xy;
 illumination=inData.z;
 material=uint(max(0.0,inData.w));
 opacity=inExtra.x;
 planeDistance=inExtra.y;
}
