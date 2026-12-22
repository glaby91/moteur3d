// Linear RGB, normalized n/v/l, roughness in [0.04,0.98].
vec3 spvBrdf(vec3 n,vec3 v,vec3 l,vec3 base,float roughness,float metallic,vec3 f0,vec3 radiance){
 float nl=max(dot(n,l),0.0),nv=max(dot(n,v),0.0);
 if(nl<=0.0||nv<=0.0)return vec3(0);
 vec3 hv=v+l;float h2=dot(hv,hv);if(h2<1e-12)return vec3(0);
 vec3 h=hv*inversesqrt(h2);
 float nh=max(dot(n,h),0.0),vh=clamp(dot(v,h),0.0,1.0);
 float a=roughness*roughness,a2=a*a,d=nh*nh*(a2-1.0)+1.0;
 float D=a2/max(3.14159265*d*d,1e-8);
 float k=(roughness+1.0)*(roughness+1.0)/8.0;
 float G=(nv/(nv*(1.0-k)+k))*(nl/(nl*(1.0-k)+k));
 vec3 F=f0+(1.0-f0)*pow(1.0-vh,5.0);
 return ((1.0-F)*(1.0-metallic)*base/3.14159265+D*G*F/max(4.0*nv*nl,1e-6))*radiance*nl;
}
vec3 spvInterpolatedNormal(vec3 n0,vec3 n1,vec3 n2,vec2 uv){return normalize(n0*(1.0-uv.x-uv.y)+n1*uv.x+n2*uv.y);}
vec2 spvInterpolatedUV(vec2 a,vec2 b,vec2 c,vec2 uv){return a*(1.0-uv.x-uv.y)+b*uv.x+c*uv.y;}
