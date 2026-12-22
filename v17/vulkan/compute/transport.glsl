// Helpers for a future iterative shading kernel; no recursive dispatch.
float spvTransmissionWeight(float transmission,float dielectricF0,vec3 geom,vec3 direction){
 float facing=clamp(abs(dot(geom,direction)),0.0,1.0);
 float f0=clamp(dielectricF0,0.0,1.0);
 float fresnel=f0+(1.0-f0)*pow(1.0-facing,5.0);
 return clamp(transmission*(1.0-fresnel),0.0,1.0);
}
bool spvExhausted(vec3 throughput){return max(throughput.x,max(throughput.y,throughput.z))<.02;}
vec3 spvDiffuseDirection(vec3 n,float u,float v){
 vec3 axis=abs(n.y)<.9?vec3(0,1,0):vec3(1,0,0);
 vec3 t=normalize(cross(axis,n)),b=normalize(cross(n,t));
 float r=sqrt(u),phi=6.28318530718*v;
 return normalize(t*(r*cos(phi))+b*(r*sin(phi))+n*sqrt(max(0.0,1.0-u)));
}
