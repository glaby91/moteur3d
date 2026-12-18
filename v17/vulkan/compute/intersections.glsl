bool intersectBounds(Ray ray,bvec3 parallel,float rayNear,vec3 lo,vec3 hi,float limit){
 float nearT=rayNear,farT=limit;
 for(uint axis=0;axis<3;++axis){
  float origin=ray.origin[axis],direction=ray.direction[axis];
  if(parallel[axis]){if(origin<lo[axis]||origin>hi[axis])return false;}
  else{float a=(lo[axis]-origin)/direction,b=(hi[axis]-origin)/direction;
   nearT=max(nearT,min(a,b));farT=min(farT,max(a,b));if(farT<nearT)return false;}
 }
 return true;
}
bool intersectTriangle(Ray ray,Triangle tri,out float t,out vec2 uv){
 vec3 e1=tri.p1-tri.p0,e2=tri.p2-tri.p0,p=cross(ray.direction,e2);
 float det=dot(e1,p);t=0.0;uv=vec2(0);
 if(abs(det)<1e-9)return false;
 float inv=1.0/det;vec3 s=ray.origin-tri.p0;
 float u=dot(s,p)*inv;if(u<0.0||u>1.0)return false;
 vec3 q=cross(s,e1);float v=dot(ray.direction,q)*inv;
 if(v<0.0||u+v>1.0)return false;
 t=dot(e2,q)*inv;uv=vec2(u,v);
 return t>max(pc.nearPlane,.0001)&&t<pc.farPlane;
}
