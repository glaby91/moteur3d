#include "m3d_engine.h"
#include "m3d_zshadow.h"
#include "m3d_zshadow004.h"
#include "m3d_zshadow005.h"

namespace m3d {
void stampImmutableShadow(ShadowMap& shadow) noexcept {
 // Shared by all frontend modules and the production host; no per-DLL collisions.
 static std::atomic<uint64_t> next{1};
 uint64_t serial=next.load(std::memory_order_relaxed);
 // Saturate on exhaustion rather than reusing a potentially live cache key.
 while(serial!=0){
  const uint64_t successor=serial==UINT64_MAX?0:serial+1;
  if(next.compare_exchange_weak(serial,successor,std::memory_order_relaxed)){
   shadow.immutableSerial=serial;return;
  }
 }
 shadow.immutableSerial=0;
}
ShadowMap buildShadow(const Scene&s,Stats&st){return buildShadow(s,st,sun);}
ShadowMap buildShadow(const Scene&s,Stats&st,V projectionDirection){
 return buildShadowLimited(s,st,projectionDirection,0);
}
ShadowMap buildShadowLimited(const Scene&s,Stats&st,V projectionDirection,unsigned workerLimit){
 ShadowMap m;zshadow::fit(m,s,projectionDirection);
 const int width=shadowWidth(m);
 m.d.resize(size_t(width)*m.size);
 zshadow005::traceRows(s,m,m.d,width,m.size,2*m.span/m.size,0.f,0.f,st,true,workerLimit);
 zshadow005::buildGlobal(m,s,st,workerLimit);
 // Z Shadow 004: refine actual depth discontinuities with true subtexel samples.
 zshadow004::build(m,s,st);
 // Optional optical/atmosphere passes retain the unchanged center depth map.
 // Keep legacy extrema members empty.
 return m;
}
static V shadowReceiverNormal(const Scene& s,const Hit& h){
 if(h.id>=0){const Obj& o=s.obj[size_t(h.id)];
  if(o.kind==Kind::Triangle)return cross(o.len2>0?o.center:o.b-o.a,o.len2>0?o.core:o.c-o.a);
 }
 return h.n;
}
static float visibility(const ShadowMap&m,V p,V receiverN,Stats*st){
 const int width=shadowWidth(m);
 if(m.size<5||width<5||m.d.size()!=size_t(width)*m.size)return 1.f;
 const V q=p-m.base,light=zshadow::direction(m);
 const float scale=m.size/(2*m.span),centerX=width*.5f-.5f,centerY=m.size*.5f-.5f;
 const float sx=dot(q,m.right)*scale+centerX,sy=dot(q,m.up)*scale+centerY;
 if(!std::isfinite(sx)||!std::isfinite(sy))return 1.f;
 const float td=m.dist-dot(q,light),nd=dot(receiverN,light);
 float rx=0.f,ry=0.f,bias=.095f;
 if(std::abs(nd)>.05f*length(receiverN)){
  rx=dot(receiverN,shadowDualRight(m))/(nd*scale);ry=dot(receiverN,shadowDualUp(m))/(nd*scale);
  bias=.005f+.000002f*std::abs(td);
 }
 const bool fine=sx>=1.5f&&sy>=1.5f&&sx<width-2.5f&&sy<m.size-2.5f;
 const bool hasGlobal=zshadow005::globalReady(m);
 const float fineBlend=hasGlobal?zshadow005::fineWeight(m,sx,sy):(fine?1.f:0.f);
 if(!fine||fineBlend<=0.f)return zshadow005::globalVisibility(m,q,td,rx,ry,bias,st);
 const int x=int(std::floor(sx+.5f)),y=int(std::floor(sy+.5f));
 const auto combine=[&](float v){return fineBlend>=1.f?v:fineBlend*v+(1.f-fineBlend)*zshadow005::globalVisibility(m,q,td,rx,ry,bias,st);};
 if(shadowEdgeReady(m)){
  const int ix=int(std::floor(sx)),iy=int(std::floor(sy));
  const float fx=sx-ix,fy=sy-iy;
  float v=0.f;
  for(int j=0;j<2;++j)for(int i=0;i<2;++i){
   const float dx=ix+i-sx,dy=iy+j-sy;
   v+=(i?fx:1.f-fx)*(j?fy:1.f-fy)*zshadow004::cell(m,ix+i,iy+j,td+rx*dx+ry*dy,rx,ry,bias,st);
  }
  return combine(.16f+.84f*clampf(v,0.f,1.f));
 }
 // Manual/legacy maps and allocation failure use the original safe filter.
 float visible=0.f,weight=0.f;
 for(int j=-1;j<=1;++j)for(int i=-1;i<=1;++i){
  const float dx=x+i-sx,dy=y+j-sy;
  const float w=std::max(0.f,1.5f-std::abs(dx))*std::max(0.f,1.5f-std::abs(dy));
  if(st)++st->depthReads;
  visible+=w*(td+rx*dx+ry*dy<=m.d[size_t(y+j)*width+x+i]+bias?1.f:0.f);weight+=w;
 }
 return combine(.16f+.84f*visible/std::max(weight,.0001f));
}
enum class LegacyMaterialTag {Other,Sports,M_seatSteel,M_seatFabricClean,M_seatTrim,M_seatVinylBrown,M_seatSupportPaint,M_seatWood,M_mural,M_concrete,M_stone,M_brick,M_glass,M_raptureGlass,M_raptureStone,M_asphalt,M_sand,M_wood,M_sea,M_orange,M_carSilver,M_carBlue,M_carGreen,M_classicBody,M_raptureBronze,M_foam,M_led,M_taillight,M_neon,M_lamp,M_windowlit,M_puddle,M_metal,M_wheelMetal,M_carGlass,M_taxi,M_mutant,M_scar,M_wound};
static LegacyMaterialTag classifyLegacyMaterial(const std::string& name){
 if(name=="seatSteel")return LegacyMaterialTag::M_seatSteel;
 if(name=="seatFabricClean")return LegacyMaterialTag::M_seatFabricClean;
 if(name=="seatTrim")return LegacyMaterialTag::M_seatTrim;
 if(name=="seatVinylBrown")return LegacyMaterialTag::M_seatVinylBrown;
 if(name=="seatSupportPaint")return LegacyMaterialTag::M_seatSupportPaint;
 if(name=="seatWood")return LegacyMaterialTag::M_seatWood;
 if(name=="mural")return LegacyMaterialTag::M_mural;
 if(name=="concrete")return LegacyMaterialTag::M_concrete;
 if(name=="stone")return LegacyMaterialTag::M_stone;
 if(name=="brick")return LegacyMaterialTag::M_brick;
 if(name=="glass")return LegacyMaterialTag::M_glass;
 if(name=="raptureGlass")return LegacyMaterialTag::M_raptureGlass;
 if(name=="raptureStone")return LegacyMaterialTag::M_raptureStone;
 if(name=="asphalt")return LegacyMaterialTag::M_asphalt;
 if(name=="sand")return LegacyMaterialTag::M_sand;
 if(name=="wood")return LegacyMaterialTag::M_wood;
 if(name=="sea")return LegacyMaterialTag::M_sea;
 if(name=="orange")return LegacyMaterialTag::M_orange;
 if(name=="carSilver")return LegacyMaterialTag::M_carSilver;
 if(name=="carBlue")return LegacyMaterialTag::M_carBlue;
 if(name=="carGreen")return LegacyMaterialTag::M_carGreen;
 if(name=="classicBody")return LegacyMaterialTag::M_classicBody;
 if(name=="raptureBronze")return LegacyMaterialTag::M_raptureBronze;
 if(name=="foam")return LegacyMaterialTag::M_foam;
 if(name=="led")return LegacyMaterialTag::M_led;
 if(name=="taillight")return LegacyMaterialTag::M_taillight;
 if(name=="neon")return LegacyMaterialTag::M_neon;
 if(name=="lamp")return LegacyMaterialTag::M_lamp;
 if(name=="windowlit")return LegacyMaterialTag::M_windowlit;
 if(name=="puddle")return LegacyMaterialTag::M_puddle;
 if(name=="metal")return LegacyMaterialTag::M_metal;
 if(name=="wheelMetal")return LegacyMaterialTag::M_wheelMetal;
 if(name=="carGlass")return LegacyMaterialTag::M_carGlass;
 if(name=="taxi")return LegacyMaterialTag::M_taxi;
 if(name=="mutant")return LegacyMaterialTag::M_mutant;
 if(name=="scar")return LegacyMaterialTag::M_scar;
 if(name=="wound")return LegacyMaterialTag::M_wound;
 if(name.rfind("sports",0)==0)return LegacyMaterialTag::Sports;
 return LegacyMaterialTag::Other;
}
static LegacyMaterialTag legacyMaterialTag(const Scene& scene,size_t index){
 // A tiny worker-local cache avoids changing shared Scene/Material ABI.
 // Tracked scene edits invalidate the cache; untracked legacy scenes are never cached.
 if(!scene.gpuCacheIdentity)return classifyLegacyMaterial(scene.mat[index].name);
 struct Entry{size_t index=0;LegacyMaterialTag tag=LegacyMaterialTag::Other;bool valid=false;};
 struct Cache{uint64_t identity=0,revision=0;std::array<Entry,256> entries{};};
 static thread_local Cache cache;
 if(cache.identity!=scene.gpuCacheIdentity||cache.revision!=scene.gpuCacheRevision){
  cache.identity=scene.gpuCacheIdentity;cache.revision=scene.gpuCacheRevision;
  for(auto& e:cache.entries)e.valid=false;
 }
 auto& e=cache.entries[index%cache.entries.size()];
 if(!e.valid||e.index!=index){e.index=index;e.tag=classifyLegacyMaterial(scene.mat[index].name);e.valid=true;}
 return e.tag;
}
static V uvAt(const Scene&s,const Obj&o,V p,V n){
 if(o.kind==Kind::Triangle){
  const V e1=o.len2>0?o.center:o.b-o.a,e2=o.len2>0?o.core:o.c-o.a,q=p-o.a;
  const float d00=o.len2>0?o.uv0.z:dot(e1,e1),d01=o.len2>0?o.uv1.z:dot(e1,e2),d11=o.len2>0?o.uv2.z:dot(e2,e2),den=d00*d11-d01*d01,inv=o.len2>0?o.len2:1.f/den;
  const float du1=o.uv1.x-o.uv0.x,du2=o.uv2.x-o.uv0.x,dv1=o.uv1.y-o.uv0.y,dv2=o.uv2.y-o.uv0.y;
  const float d20=dot(q,e1),d21=dot(q,e2),b1=(d11*d20-d01*d21)*inv,b2=(d00*d21-d01*d20)*inv,b0=1-b1-b2;
  const V gradU=(e1*(du1*d11-du2*d01)+e2*(du2*d00-du1*d01))*inv;
  const V gradV=(e1*(dv1*d11-dv2*d01)+e2*(dv2*d00-dv1*d01))*inv;
  const float guu=dot(gradU,gradU),guv=dot(gradU,gradV),gvv=dot(gradV,gradV);
  const float uvDensity=std::sqrt(std::max(1e-12f,.5f*(guu+gvv+std::sqrt(std::max(0.f,(guu-gvv)*(guu-gvv)+4.f*guv*guv)))));
  return{o.uv0.x*b0+o.uv1.x*b1+o.uv2.x*b2,o.uv0.y*b0+o.uv1.y*b1+o.uv2.y*b2,uvDensity};
 }
 if(o.kind==Kind::Ellipse)return{std::atan2((p.z-o.a.z)/o.b.z,(p.x-o.a.x)/o.b.x)/(2*PI)*2.5f,(.5f-std::asin(clampf((p.y-o.a.y)/o.b.y,-1,1))/PI)*2.5f,.9f};
 if(o.kind==Kind::Capsule){V ba=o.b-o.a,q=p-o.a;float h=clampf(dot(q,ba)/o.len2,0,1);V radial=q-ba*h;return{std::atan2(radial.z,radial.x)/(2*PI),(h*std::sqrt(o.len2)+std::asin(clampf(radial.y/o.r,-1,1))*o.r)*.55f,.72f};}
 if(o.kind==Kind::Cone){V q=p-o.a;return{std::atan2(q.z,q.x)/(2*PI)*3,dot(q,o.n0)*.84f,.8f};}
 const auto mat=legacyMaterialTag(s,size_t(o.mat));float scale=mat==LegacyMaterialTag::M_seatSteel?.95f:(mat==LegacyMaterialTag::M_seatFabricClean||mat==LegacyMaterialTag::M_seatTrim||mat==LegacyMaterialTag::M_seatVinylBrown||mat==LegacyMaterialTag::M_seatSupportPaint)?.85f:mat==LegacyMaterialTag::M_seatWood?.65f:mat==LegacyMaterialTag::M_mural?.075f:mat==LegacyMaterialTag::M_concrete?.34f:(mat==LegacyMaterialTag::M_stone||mat==LegacyMaterialTag::M_brick)?.28f:(mat==LegacyMaterialTag::M_glass||mat==LegacyMaterialTag::M_raptureGlass||mat==LegacyMaterialTag::M_raptureStone)?.16f:.65f,ax=std::abs(n.x),ay=std::abs(n.y),az=std::abs(n.z);
 if(ay>=ax&&ay>=az)return{p.x*scale,p.z*scale,scale};
 if(ax>=az)return{p.z*scale,p.y*scale,scale};
 return{p.x*scale,p.y*scale,scale};
}
static V sampleMipChain(const std::vector<Level>& mip,float u,float v,float footprint,Stats&st){
 if(mip.empty())return{128,128,128};
 const float lod=clampf(std::log2(std::max(1.f,footprint)),0.f,(float)mip.size()-1);
 const size_t lo=(size_t)std::floor(lod),hi=std::min(lo+1,mip.size()-1);const float blend=lod-(float)lo;
 auto sampleLevel=[&](size_t level){
  const Level& l=mip[level];const int n=(int)l.size,mask=n-1;const float fxp=u*n-.5f,fyp=v*n-.5f;
  const int ix=(int)std::floor(fxp),iy=(int)std::floor(fyp);const float ax=fxp-ix,ay=fyp-iy;
  const int x0=ix&mask,y0=iy&mask,x1=(x0+1)&mask,y1=(y0+1)&mask;
  const uint16_t a=l.p[y0*n+x0],b=l.p[y0*n+x1],c=l.p[y1*n+x0],d=l.p[y1*n+x1];
  const float w0=(1-ax)*(1-ay),w1=ax*(1-ay),w2=(1-ax)*ay,w3=ax*ay;st.texels+=4;
  if(st.avx2){st.simdTextureSamples++;return sampleRgb565Avx2(a,b,c,d,w0,w1,w2,w3);}
  const float r=((a>>11)*w0+(b>>11)*w1+(c>>11)*w2+(d>>11)*w3)*255/31;
  const float g=(((a>>5&63)*w0+(b>>5&63)*w1+(c>>5&63)*w2+(d>>5&63)*w3)*255/63);
  const float bl=((a&31)*w0+(b&31)*w1+(c&31)*w2+(d&31)*w3)*255/31;
  return V{std::floor(r+.5f),std::floor(g+.5f),std::floor(bl+.5f)};
 };
 const V a=sampleLevel(lo);if(lo==hi)return a;const V b=sampleLevel(hi);return a*(1-blend)+b*blend;
}
static V sampleColorMipChain(const std::vector<ColorLevel>& mip,float u,float v,float footprint,bool clampToEdge,Stats&st){
 if(mip.empty())return{128,128,128};
 const float lod=clampf(std::log2(std::max(1.f,footprint)),0.f,(float)mip.size()-1);
 const size_t lo=(size_t)std::floor(lod),hi=std::min(lo+1,mip.size()-1);const float blend=lod-(float)lo;
 auto sampleLevel=[&](size_t level){
  const ColorLevel& l=mip[level];const int n=(int)l.size,mask=n-1;
  const float su=clampToEdge?clampf(u,0.f,1.f):u,sv=clampToEdge?clampf(v,0.f,1.f):v;
  const float fxp=su*n-.5f,fyp=sv*n-.5f;
  const int ix=(int)std::floor(fxp),iy=(int)std::floor(fyp);const float ax=fxp-ix,ay=fyp-iy;
  const int x0=clampToEdge?std::clamp(ix,0,n-1):(ix&mask),y0=clampToEdge?std::clamp(iy,0,n-1):(iy&mask);
  const int x1=clampToEdge?std::clamp(ix+1,0,n-1):((x0+1)&mask),y1=clampToEdge?std::clamp(iy+1,0,n-1):((y0+1)&mask);
  const uint32_t q[4]={l.p[size_t(y0)*n+x0],l.p[size_t(y0)*n+x1],l.p[size_t(y1)*n+x0],l.p[size_t(y1)*n+x1]};
  const float w[4]={(1-ax)*(1-ay),ax*(1-ay),(1-ax)*ay,ax*ay};st.texels+=4;
  float r=0,g=0,b=0;for(int i=0;i<4;i++){r+=((q[i]>>16)&255)*w[i];g+=((q[i]>>8)&255)*w[i];b+=(q[i]&255)*w[i];}
  return V{std::floor(r+.5f),std::floor(g+.5f),std::floor(b+.5f)};
 };
 const V a=sampleLevel(lo);if(lo==hi)return a;const V b=sampleLevel(hi);return a*(1-blend)+b*blend;
}
static uint32_t albedoSize(const Material& m){return !m.colorMip.empty()?m.colorMip.front().size:(!m.mip.empty()?m.mip.front().size:512);}
static V texSample(const Material&m,float u,float v,float footprint,Stats&st){return !m.colorMip.empty()?sampleColorMipChain(m.colorMip,u,v,footprint,m.imageAlbedo,st):sampleMipChain(m.mip,u,v,footprint,st);}
static V sky(V d,bool fog,bool deepOcean=false){
 if(deepOcean){
  const float k=clampf(d.y*.5f+.5f,0,1);
  const float horizon=1.f-clampf(std::abs(d.y)*2.f,0,1);
  V c=V{4,15,27}*(1-k)+V{10,37,51}*k+V{10,28,36}*horizon;
  if(fog)c=c*.86f+V{13,52,62}*.14f;
  return c;
 }
 float k=clampf((d.y+.10f)*1.10f,0.f,1.f);V c=skyHorizon*(1-k)+skyZenith*k;float nearDist=std::max(0.f,dot(d,sun)),g=(std::pow(nearDist,92)*12+std::pow(nearDist,28)*2.2f)*daylight;c=c+V{g*sunTint.x/255.f,g*.82f*sunTint.y/255.f,g*.62f*sunTint.z/255.f};if(daylight>.05f&&nearDist>.99975f)c=sunTint;else if(daylight>.05f&&nearDist>.9985f)c=c+V{sunTint.x*.141f,sunTint.y*.123f,sunTint.z*.093f};if(fog&&d.y>-.08f){float w=std::sin(d.x*11.7f+d.z*4.2f)*std::sin(d.z*8.4f-d.y*15.1f)+.54f*std::sin(d.x*23.2f+d.y*10.4f)*std::cos(d.z*13.8f),cloud=clampf((w-.45f)*2.4f,0,1)*clampf((d.y+.16f)*3,0,1)*daylight;c=c*(1-cloud)+V{174,182,186}*cloud;}if(daylight<.18f){V moon=norm({-sun.x,.46f,-sun.z});float md=std::max(0.f,dot(d,moon)),a=std::pow(md,18)*.10f*(1-daylight),disc=clampf((md-.9994f)*1200.f,0,1)*(1-daylight);c=c+V{246,214,178}*(a+disc*.72f);}return c;
}
// Procedural bump mapping: perturb the shading normal without changing geometry.
static V bumpNormal(LegacyMaterialTag mat,V p,V n,float pixelFootprint){
 float amp=0,f1=0,f2=0;
 if(mat==LegacyMaterialTag::M_asphalt){amp=.0018f;f1=72.f;f2=125.f;}
 else if(mat==LegacyMaterialTag::M_sand){amp=.0035f;f1=28.f;f2=48.f;}
 else if(mat==LegacyMaterialTag::M_concrete){amp=.0009f;f1=68.f;f2=104.f;}
 else if(mat==LegacyMaterialTag::M_stone){amp=.0060f;f1=32.f;f2=54.f;}
 else if(mat==LegacyMaterialTag::M_wood){amp=.0007f;f1=90.f;f2=140.f;}
 else if(mat==LegacyMaterialTag::M_brick){amp=.0012f;f1=58.f;f2=96.f;}
 else if(mat==LegacyMaterialTag::M_sea){amp=.00055f;f1=160.f;f2=230.f;}
 else if(mat==LegacyMaterialTag::M_orange){amp=.00115f;f1=54.f;f2=103.f;}
 else return n;
 const V d1=norm({.76f,.45f,.47f}),d2=norm({-.22f,.92f,.32f});
 const float a=dot(p,d1)*f1,b=dot(p,d2)*f2;
 V grad=d1*(amp*f1*.65f*std::cos(a))+d2*(amp*f2*.35f*std::cos(b));
 grad=grad-n*dot(grad,n);
 const float fade=clampf(1.f-pixelFootprint*std::max(f1,f2)/PI,0.f,1.f);
 return norm(n-grad*fade);
}
static V mappedNormal(const Material&m,const Obj&o,V n,float u,float v,float footprint,Stats&st){
 V t,b;
 if(o.kind==Kind::Triangle){
  V e1=o.len2>0?o.center:o.b-o.a,e2=o.len2>0?o.core:o.c-o.a;float du1=o.uv1.x-o.uv0.x,dv1=o.uv1.y-o.uv0.y,du2=o.uv2.x-o.uv0.x,dv2=o.uv2.y-o.uv0.y,det=du1*dv2-du2*dv1;
  const float uvScale2=(du1*du1+dv1*dv1)*(du2*du2+dv2*dv2);
  if(uvScale2>1e-30f&&det*det>1e-10f*uvScale2){float handed=det<0?-1.f:1.f;t=(e1*dv2-e2*dv1)*handed;V rawB=(e2*du1-e1*du2)*handed;t=t-n*dot(t,n);if(dot(t,t)<=1e-30f)return n;t=norm(t);b=norm(cross(n,t))*(dot(cross(n,t),rawB)<0?-1.f:1.f);}
  else return n;
 }
 if(length(t)<1e-6f){V axis=std::abs(n.y)<.92f?V{0,1,0}:V{1,0,0};t=norm(cross(axis,n));b=norm(cross(n,t));}
 V tex=sampleMipChain(m.normalMip,u,v,footprint,st),q=norm({(tex.x/127.5f-1.f)*1.25f,(tex.y/127.5f-1.f)*1.25f,tex.z/127.5f-1.f});
 return norm(t*q.x+b*q.y+n*q.z);
}
// CPU ray-tracing backends can afford a real visibility query for local
// lights. Raster backends use their GPU-side light-volume rejection instead.
static bool pointLightVisible(const Scene& s,V p,V n,V direction,float distance,
                              int sourceObject,Stats& st){
 if(distance<=.055f)return true;
 const Ray shadow{p+n*.025f,direction};
 Hit blocker;
 ++st.rays;++st.shadowRays;
 closest(s,shadow,blocker,&st,true,sourceObject,true,distance-.045f);
 return blocker.id==-1;
}
V shade(const Scene&s,const ShadowMap&sm,const Camera&cam,const Ray&r,const Hit&h,Stats&st,bool fog,bool reflections){if(h.id==-1)return sky(r.d,fog,s.underwaterEnvironment);V p=h.p,n=h.n;int mi=h.id==-2?groundMaterial(s,p):h.mat;const auto mat=legacyMaterialTag(s,size_t(mi));const bool carPaint=mat==LegacyMaterialTag::Sports||mat==LegacyMaterialTag::M_carSilver||mat==LegacyMaterialTag::M_carBlue||mat==LegacyMaterialTag::M_carGreen||mat==LegacyMaterialTag::M_classicBody;const bool raptureSurface=mat==LegacyMaterialTag::M_raptureStone||mat==LegacyMaterialTag::M_raptureBronze||mat==LegacyMaterialTag::M_raptureGlass;V uv;float footprint=1,worldFootprint=h.t*cam.pixelAngle;const Obj*o=h.id>=0?&s.obj[h.id]:nullptr;if(h.id==-2){uv={p.x*.34f,p.z*.34f,.34f};}else{uv=uvAt(s,*o,p,n);float slope=std::max(.16f,std::abs(dot(n,r.d)));worldFootprint=h.t*cam.pixelAngle/slope;footprint=float(albedoSize(s.mat[mi]))*worldFootprint*uv.z;}const Material&material=s.mat[mi];if(o&&!material.imageAlbedo&&!material.normalMip.empty())n=mappedNormal(material,*o,n,uv.x,uv.y,footprint,st);else if(!material.imageAlbedo)n=bumpNormal(mat,p,n,worldFootprint);V base=texSample(material,uv.x,uv.y,footprint,st);float roughness=material.imageAlbedo?material.imageAlbedoRoughness:(material.roughnessMip.empty()?.72f:clampf(sampleMipChain(material.roughnessMip,uv.x,uv.y,footprint,st).x/255.f,.08f,.98f));roughness=clampf(roughness*material.roughnessScale,.04f,.98f);float ndotl=std::max(0.f,dot(n,sun)),vis=daylight>.001f?visibility(sm,p,shadowReceiverNormal(s,h),&st):1.f,direct=ndotl*vis*daylight,diffuseLevel=mat==LegacyMaterialTag::M_foam?.60f+.30f*daylight+.24f*direct:mat==LegacyMaterialTag::M_orange?.34f+.43f*daylight+.26f*direct:carPaint?.32f+.42f*daylight+.32f*direct:raptureSurface?.42f+.28f*daylight+.50f*direct:.30f+.44f*daylight+.56f*direct;// Generic daylight shading: a normal-facing sky model helps *any* scene
 // reveal relief in its own PBR normal maps without scene-name rules.
 if(!s.underwaterEnvironment){
   const float skyFacing=clampf(.5f+.5f*n.y,0.f,1.f);
   diffuseLevel=(diffuseLevel-.10f*daylight)*(.72f+.28f*skyFacing)+.13f*direct;
 }
 V c=base*(diffuseLevel*(1.f-.7f*material.metallic));float glow=mat==LegacyMaterialTag::M_led?1.35f*lampFactor:mat==LegacyMaterialTag::M_taillight?1.05f*lampFactor:mat==LegacyMaterialTag::M_neon?1.1f:mat==LegacyMaterialTag::M_lamp?1.5f*lampFactor:mat==LegacyMaterialTag::M_windowlit?.88f:0;if(glow)c=c+base*glow;if(mat==LegacyMaterialTag::M_lamp)c=c+V{255,166,91}*(2.65f*lampFactor);if(mat==LegacyMaterialTag::M_led)c=c+V{255,217,165}*(1.33f*lampFactor);if(mat==LegacyMaterialTag::M_taillight)c=c+V{255,28,12}*(1.25f*lampFactor);if(daylight<1.f)c=c+V{28.f,13.f,4.f}*(1-daylight);float spec=mat==LegacyMaterialTag::M_sea?.46f:mat==LegacyMaterialTag::M_puddle?.64f:mat==LegacyMaterialTag::M_glass?.27f:(mat==LegacyMaterialTag::M_metal||mat==LegacyMaterialTag::M_seatSteel)?.24f:mat==LegacyMaterialTag::M_carSilver?.94f:carPaint?.68f:mat==LegacyMaterialTag::M_wheelMetal?.34f:mat==LegacyMaterialTag::M_carGlass?.52f:mat==LegacyMaterialTag::M_taxi?.2f:mat==LegacyMaterialTag::M_mutant?.23f:mat==LegacyMaterialTag::M_scar?.28f:mat==LegacyMaterialTag::M_wound?.19f:mat==LegacyMaterialTag::M_asphalt?.16f:mat==LegacyMaterialTag::M_orange?.045f+.16f*(1.f-roughness):(material.reflectivityPercent>0?.20f*material.reflectivityPercent/100.f:0.f);spec=std::max(spec,material.metallic*.72f);if(spec){V refl=n*(2*ndotl)-sun;float power=mat==LegacyMaterialTag::M_sea?25:mat==LegacyMaterialTag::M_puddle?18:mat==LegacyMaterialTag::M_asphalt?13:mat==LegacyMaterialTag::M_mutant?29:mat==LegacyMaterialTag::M_scar?35:mat==LegacyMaterialTag::M_wound?20:mat==LegacyMaterialTag::M_carSilver?52:carPaint?30:mat==LegacyMaterialTag::M_wheelMetal?42:mat==LegacyMaterialTag::M_carGlass?38:mat==LegacyMaterialTag::M_orange?42:34;if(!material.roughnessMip.empty())power=clampf(2.f/(roughness*roughness)-2.f,8.f,80.f);float shine=std::pow(std::max(0.f,-dot(r.d,refl)),power)*spec*vis*daylight;float moonSheen=mat==LegacyMaterialTag::M_sea?std::pow(std::max(0.f,-dot(r.d,refl)),17)*.42f*(1-daylight):0;c=c+V{178,202,214}*shine+V{148,169,196}*moonSheen;}
 // The AVX2 accumulator has no visibility query, so using it here would
 // reintroduce light leaks behind walls. Keep the scalar path and let its
 // early radius/front-face tests avoid rays for lights that cannot contribute.
 auto applyPointLight=[&](const Light&l,float scale){float wet=mat==LegacyMaterialTag::M_puddle?.48f:mat==LegacyMaterialTag::M_asphalt?.25f:mat==LegacyMaterialTag::M_raptureStone?.17f:mat==LegacyMaterialTag::M_raptureBronze?.24f:carPaint?.74f:mat==LegacyMaterialTag::M_taxi?.10f:mat==LegacyMaterialTag::M_concrete?.12f:mat==LegacyMaterialTag::M_wood?.18f:0;V q=l.p-p;float d2=dot(q,q),r2=l.radius*l.radius;if(d2>=r2||d2<1e-5f)return;float d=std::sqrt(d2);V ld=q/d;float beam=zlight::angular(l,ld*-1.f);if(beam<=0.f)return;float edge=1-d/l.radius,energy=edge*edge*l.intensity*scale*beam,lam=std::max(0.f,dot(n,ld));if(lam<=0.f&&!wet)return;if(!pointLightVisible(s,p,n,ld,d,h.id,st))return;c=c+V{l.color.x,l.color.y,l.color.z}*(energy*lam*.27f);if(wet){V half=norm(ld-r.d);float sp=std::pow(std::max(0.f,dot(n,half)),mat==LegacyMaterialTag::M_asphalt?18:carPaint?14:38)*energy*wet;c=c+V{l.color.x,l.color.y,l.color.z}*sp;}};
 zlight::forEach(s,applyPointLight);
 if(reflections&&s.mat[mi].reflectivityPercent){V rd=norm(r.d-n*(2.f*dot(r.d,n)));float grazing=1.f-clampf(-dot(r.d,n),0.f,1.f);float profile=mat==LegacyMaterialTag::M_sea?(.27f+.24f*grazing)/.51f:mat==LegacyMaterialTag::M_carSilver?(.70f+.25f*std::pow(grazing,3))/.95f:(mat==LegacyMaterialTag::M_carGlass||mat==LegacyMaterialTag::M_glass)?(.14f+.28f*grazing)/.42f:(.07f+.22f*std::pow(grazing,5))/.29f;float amount=(s.mat[mi].reflectivityPercent*.01f)*profile;V reflected{0,0,0};int taps=mat==LegacyMaterialTag::M_sea?2:1;for(int k=0;k<taps;k++){V dir=rd;if(k){V axis=std::abs(rd.y)>.92f?V{1,0,0}:V{0,1,0},tangent=norm(cross(rd,axis)),bitangent=norm(cross(rd,tangent));dir=norm(rd+tangent*.045f+bitangent*.03f);}Ray rr{p+n*.035f,dir};Hit rh;closest(s,rr,rh,&st);st.rays++;if(rh.id==-1)st.sky++;else st.hits++;reflected=reflected+shade(s,sm,cam,rr,rh,st,fog,false);}reflected=reflected*(1.f/taps);if(mat==LegacyMaterialTag::M_carSilver)reflected={reflected.x*.84f,reflected.y*.84f,reflected.z*.84f};c=c*(1.f-amount)+reflected*amount;} if(fog){float f=1-std::exp(-h.t*.038f);c=c*(1-f)+skyHorizon*f;}return{clampf(c.x,0,255),clampf(c.y,0,255),clampf(c.z,0,255)};}

V traceColor(const Scene&s,const ShadowMap&sm,const Camera&cam,const Ray&input,Stats&st,bool fog){
 Ray ray=input;V result{0,0,0};float remaining=1.f;int ignore=-1;
 for(int layer=0;layer<8;layer++){
  Hit hit;closest(s,ray,hit,&st,true,ignore);st.rays++;
  if(hit.id==-1)st.sky++;else st.hits++;
  const uint8_t transmission=hit.id>=0?s.mat[hit.mat].transmissionPercent:0;
  if(!transmission){result=result+shade(s,sm,cam,ray,hit,st,fog,true)*remaining;return result;}

  const Material& material=s.mat[hit.mat];
  V normal=dot(ray.d,hit.n)<0?hit.n:hit.n*-1.f;
  const float cosine=clampf(-dot(ray.d,normal),0.f,1.f);
  const float rawIor=material.refractiveIndex;
  const float ior=std::isfinite(rawIor)?clampf(rawIor,1.0001f,3.f):1.5f;
  const float f0=(ior-1.f)/(ior+1.f),f02=f0*f0;
  const float fresnel=f02+(1.f-f02)*std::pow(1.f-cosine,5.f);
  const bool entering=dot(ray.d,hit.n)<0.f;
  const float eta=entering?1.f/ior:ior;
  const float sin2=std::max(0.f,1.f-cosine*cosine),k=1.f-eta*eta*sin2;
  const bool totalInternalReflection=k<=0.f;
  // Only explicitly declared water receives the pool's boosted Fresnel
  // reflection. Glass can share water's IOR without becoming a water surface.
  const bool architecturalWater=(material.surfaceAuthored && material.waterSurface &&
      material.transmissionPercent>5);
  // Generic transmission is the engine's thin-sheet glass model: one authored
  // surface has no paired exit interface, so bending it with Snell here creates
  // a false glass-to-air transition on back-face hits (and spurious TIR). Keep
  // its Fresnel reflection, but let the transmitted ray continue straight.
  const bool thinSheetTransmission=!architecturalWater;
  const float waterEdge=std::pow(1.f-cosine,3.f);
  const bool appliesTotalInternalReflection=!thinSheetTransmission&&totalInternalReflection;
  const float reflectedWeight=appliesTotalInternalReflection?1.f:
      architecturalWater?clampf(.15f+.32f*waterEdge,0.f,.72f):fresnel;
  const float pass=appliesTotalInternalReflection?0.f:(transmission*.01f)*(1.f-fresnel);

  V surface=shade(s,sm,cam,ray,hit,st,fog,false);
  result=result+surface*(remaining*std::max(0.f,1.f-pass-reflectedWeight));
  if(reflectedWeight>0.f){
   Ray reflected{hit.p+normal*.035f,norm(ray.d-normal*(2.f*dot(ray.d,normal)))};
   Hit rh;closest(s,reflected,rh,&st,true,hit.id);st.rays++;
   if(rh.id==-1)st.sky++;else st.hits++;
   result=result+shade(s,sm,cam,reflected,rh,st,fog,false)*(remaining*reflectedWeight);
  }
  remaining*=pass;
  if(remaining<.008f)return result;
  V direction=ray.d;
  if(!thinSheetTransmission&&!totalInternalReflection)
   direction=norm(ray.d*eta+normal*(eta*cosine-std::sqrt(k)));
  ignore=hit.id;ray={hit.p+direction*.002f,direction};
 }
 Hit tail;closest(s,ray,tail,&st,true,ignore);st.rays++;if(tail.id==-1)st.sky++;else st.hits++;
 return result+shade(s,sm,cam,ray,tail,st,fog,true)*remaining;
}
static float srgbToLinear(float x){x=clampf(x,0.f,1.f);return x<=.04045f?x/12.92f:std::pow((x+.055f)/1.055f,2.4f);}
static V rgbBytesToLinear(V c){return{srgbToLinear(c.x/255.f),srgbToLinear(c.y/255.f),srgbToLinear(c.z/255.f)};}
static V mul(V a,V b){return{a.x*b.x,a.y*b.y,a.z*b.z};}
static V oneMinus(V a){return{1.f-a.x,1.f-a.y,1.f-a.z};}
static float maxComponent(V c){return std::max(c.x,std::max(c.y,c.z));}
static float ggxDistribution(float nDotH,float roughness){
 const float a=std::max(.045f,roughness);const float a2=a*a*a*a;
 const float d=nDotH*nDotH*(a2-1.f)+1.f;return a2/(PI*d*d+1e-7f);
}
static float smithG1(float nDotV,float roughness){
 const float a=std::max(.045f,roughness),k=(a+1.f)*(a+1.f)*.125f;
 return nDotV/(nDotV*(1.f-k)+k+1e-7f);
}
static V fresnelSchlick(V f0,float vDotH){
 const float f=std::pow(1.f-clampf(vDotH,0.f,1.f),5.f);
 return f0+oneMinus(f0)*f;
}
static V offlinePbrShade(const Scene&s,const ShadowMap&sm,const Camera&cam,const Ray&r,const Hit&h,Stats&st,bool fog,bool omitSkyFill,float* roughOut=nullptr,float* metallicOut=nullptr,V* baseOut=nullptr,V* normalOut=nullptr){
 if(h.id==-1){const V env=sky(r.d,fog,s.underwaterEnvironment);return rgbBytesToLinear(env);}
 const int mi=h.id==-2?groundMaterial(s,h.p):h.mat;
 const Material& material=s.mat[mi];const auto name=legacyMaterialTag(s,size_t(mi));
 const Obj* o=h.id>=0?&s.obj[h.id]:nullptr;V n=dot(h.n,r.d)>0.f?h.n*-1.f:h.n,uv;float footprint=1.f,worldFootprint=h.t*cam.pixelAngle;
 if(h.id==-2)uv={h.p.x*.34f,h.p.z*.34f,.34f};
 else{uv=uvAt(s,*o,h.p,n);const float slope=std::max(.16f,std::abs(dot(n,r.d)));worldFootprint=h.t*cam.pixelAngle/slope;footprint=float(albedoSize(material))*worldFootprint*uv.z;}
 if(o&&!material.imageAlbedo&&!material.normalMip.empty())n=mappedNormal(material,*o,n,uv.x,uv.y,footprint,st);else if(!material.imageAlbedo)n=bumpNormal(name,h.p,n,worldFootprint);
 const V base=rgbBytesToLinear(texSample(material,uv.x,uv.y,footprint,st));
 float roughness=material.imageAlbedo?material.imageAlbedoRoughness:(material.roughnessMip.empty()?.72f:clampf(sampleMipChain(material.roughnessMip,uv.x,uv.y,footprint,st).x/255.f,.08f,.98f));roughness=clampf(roughness*material.roughnessScale,.04f,.98f);
 // V4 defines reflectivity, transmission and IOR, but no metallic channel.
 // Preserve reflectivity as dielectric F0; never reinterpret it as metallicity.
 const float iorF0=(material.refractiveIndex-1.f)*(material.refractiveIndex-1.f)/
                    ((material.refractiveIndex+1.f)*(material.refractiveIndex+1.f));
 const float f0Level=material.reflectivityOverride
     ?clampf(float(material.reflectivityPercent)*.01f,.0f,.95f):clampf(iorF0,0.f,.95f);
 const float metallic=clampf(material.metallic,0.f,1.f);
 if(roughOut)*roughOut=roughness;
 if(metallicOut)*metallicOut=metallic;
 if(baseOut)*baseOut=base;
 if(normalOut)*normalOut=n;
 const V view=norm(r.d*-1.f);const float nv=std::max(1e-4f,dot(n,view));
 const float transmission=clampf(float(material.transmissionPercent)*.01f,0.f,1.f);
 const float sheetF0=transmission>0.f&&material.thinWalled
     ?(2.f*f0Level)/(1.f+f0Level):f0Level;
 const V f0=V{sheetF0,sheetF0,sheetF0}*(1.f-metallic)+base*metallic;
 auto evaluate=[&](V l,V radiance,float visibilityFactor){const float nl=std::max(0.f,dot(n,l));if(nl<=0.f||visibilityFactor<=0.f)return V{0,0,0};const V half=norm(view+l);const float nh=std::max(0.f,dot(n,half)),vh=std::max(0.f,dot(view,half));const V F=fresnelSchlick(f0,vh);const float D=ggxDistribution(nh,roughness),G=smithG1(nv,roughness)*smithG1(nl,roughness);const V spec=F*(D*G/(4.f*nv*nl+1e-6f));const V kd=oneMinus(F)*((1.f-metallic)*(1.f-transmission));const V diff=mul(kd,base)*(1.f/PI);return mul(diff+spec,radiance)*(nl*visibilityFactor);};
 V result{0,0,0};
 const float sunVis=daylight>.001f?visibility(sm,h.p,shadowReceiverNormal(s,h),&st):1.f;
 const V sunRadiance=rgbBytesToLinear(sunTint)*(2.8f*daylight);
 result=result+evaluate(norm(sun),sunRadiance,sunVis);
 auto addPoint=[&](const Light& light,float scale){V delta=light.p-h.p;const float d2=dot(delta,delta),radius2=light.radius*light.radius;if(d2<1e-5f||d2>=radius2)return;const float d=std::sqrt(d2);const V direction=delta/d;const float beam=zlight::angular(light,direction*-1.f);if(beam<=0.f||dot(n,direction)<=0.f||!pointLightVisible(s,h.p,n,direction,d,h.id,st))return;const float edge=1.f-d/light.radius;const V radiance=rgbBytesToLinear(light.color)*(light.intensity*scale*edge*edge*.45f*beam);result=result+evaluate(direction,radiance,1.f);};
 zlight::forEach(s,addPoint);
 // Hemispheric sky irradiance: upward faces receive cooler zenith light,
 // façades receive the warmer horizon and downward faces get weaker fill.
 const float skyFacing=clampf(.5f+.5f*n.y,0.f,1.f);
 const V skyIrradiance=rgbBytesToLinear(skyZenith)*(.25f+.55f*skyFacing)+
                       rgbBytesToLinear(skyHorizon)*(.50f-.20f*skyFacing);
 if(!omitSkyFill)result=result+mul(base,skyIrradiance)*(.22f*(1.f-metallic)*(1.f-transmission));
 V emission{0,0,0};
 if(material.emissionAuthored)emission=material.emissionColor*material.emissionIntensity;
 else if(name==LegacyMaterialTag::M_lamp)emission=rgbBytesToLinear({255,166,91})*(.7f+2.f*lampFactor);
 else if(name==LegacyMaterialTag::M_led)emission=rgbBytesToLinear({255,217,165})*(.6f+lampFactor);
 else if(name==LegacyMaterialTag::M_taillight)emission=rgbBytesToLinear({255,28,12})*(1.2f*lampFactor);
 else if(name==LegacyMaterialTag::M_neon)emission=base*1.2f;
 else if(name==LegacyMaterialTag::M_windowlit)emission=base*.8f;
 result=result+emission;
 return result;
}
V traceOfflineColor(const Scene&s,const ShadowMap&sm,const Camera&cam,const Ray&input,Stats&st,bool fog,uint64_t seed,unsigned maxBounces){
 return traceMasterColor(s,sm,cam,input,st,fog,seed,maxBounces,false,1.f);
}

V traceMasterColor(const Scene&s,const ShadowMap&sm,const Camera&cam,const Ray&input,
 Stats&st,bool fog,uint64_t seed,unsigned maxBounces,bool omitSkyFill,float primaryFootprint){
 Camera primary=cam;
 primary.pixelAngle*=primaryFootprint;
 auto random01=[&](){seed+=0x9e3779b97f4a7c15ull;uint64_t z=seed;z=(z^(z>>30))*0xbf58476d1ce4e5b9ull;z=(z^(z>>27))*0x94d049bb133111ebull;z^=z>>31;return float((z>>40)&0xffffffu)/16777216.f;};
 maxBounces=clampCpuPathBounces(maxBounces);
 struct Medium {int material=-1;float ior=1.f;V absorption{};};
 std::array<Medium,16> media{};unsigned mediumCount=0;
 V radiance{0,0,0},throughput{1,1,1};Ray ray=input;
 for(unsigned bounce=0;bounce<=maxBounces;bounce++){
  Hit hit;closest(s,ray,hit,&st,true,-1);st.rays++;if(hit.id==-1)st.sky++;else st.hits++;
  if(mediumCount&&hit.id!=-1)
   throughput=mul(throughput,beerLambert(media[mediumCount-1].absorption,hit.t));
  float roughness=.72f,metallic=0.f;V base{1,1,1},n{0,1,0};
  const V direct=offlinePbrShade(s,sm,bounce==0?primary:cam,ray,hit,st,fog,omitSkyFill,&roughness,&metallic,&base,&n);
  radiance=radiance+mul(throughput,direct);
  if(hit.id==-1||bounce==maxBounces)break;
  const Material& bounceMaterial=hit.id>=0?s.mat[hit.mat]:s.mat[groundMaterial(s,hit.p)];
  const float materialTransmission=clampf(float(bounceMaterial.transmissionPercent)*.01f,0.f,1.f);
  const float transmission=materialTransmission*(1.f-metallic);
  if(transmission>0.f){
   const bool entering=dot(ray.d,hit.n)<0.f;
   const V faceNormal=dot(ray.d,hit.n)<=0.f?norm(hit.n):norm(hit.n*-1.f);
   float etaIncident=mediumCount?media[mediumCount-1].ior:1.f;
   float etaTransmitted=bounceMaterial.refractiveIndex;
   int exitIndex=-1;
   if(!bounceMaterial.thinWalled&&!entering){
    for(int i=int(mediumCount)-1;i>=0;--i)if(media[size_t(i)].material==hit.mat){exitIndex=i;break;}
    if(exitIndex>=0){etaIncident=media[size_t(exitIndex)].ior;
     etaTransmitted=exitIndex>0?media[size_t(exitIndex-1)].ior:1.f;}
    else {etaIncident=bounceMaterial.refractiveIndex;etaTransmitted=mediumCount?media[mediumCount-1].ior:1.f;}
   }else if(bounceMaterial.thinWalled){etaIncident=1.f;etaTransmitted=bounceMaterial.refractiveIndex;}
   const float cosine=clampf(-dot(ray.d,faceNormal),0.f,1.f);
   const float exactInterfaceF=dielectricFresnel(cosine,etaIncident,etaTransmitted);
   const float authoredF0=clampf(float(bounceMaterial.reflectivityPercent)*.01f,0.f,.95f);
   const float interfaceF=exactInterfaceF>=1.f?1.f:
       (bounceMaterial.reflectivityOverride
           ?authoredF0+(1.f-authoredF0)*std::pow(1.f-cosine,5.f)
           :exactInterfaceF);
   // A thin sheet represents both interfaces with an incoherent two-surface
   // reflectance, while its transmitted direction remains straight-through.
   const float fresnel=bounceMaterial.thinWalled
       ?clampf((2.f*interfaceF)/(1.f+interfaceF),0.f,1.f):interfaceF;
   const auto lobes=surfaceLobeProbabilities(fresnel,metallic,materialTransmission);
   V direction;
   const float choice=random01();
   if(choice<lobes.reflection){
    direction=norm(ray.d-faceNormal*(2.f*dot(ray.d,faceNormal)));
    const V reflectionWeight=base*metallic+
                             V{fresnel,fresnel,fresnel}*(1.f-metallic);
    throughput=mul(throughput,reflectionWeight)/std::max(lobes.reflection,1e-6f);
   }else if(choice<lobes.reflection+lobes.transmission){
    if(bounceMaterial.thinWalled){
     direction=ray.d;
     const float eta=etaIncident/etaTransmitted;
     const float sinInternal2=eta*eta*std::max(0.f,1.f-cosine*cosine);
     const float cosineInternal=std::sqrt(std::max(.0025f,1.f-sinInternal2));
     const float opticalDistance=bounceMaterial.opticalThickness/cosineInternal;
     throughput=mul(throughput,beerLambert(
         bounceMaterial.absorptionCoefficient,opticalDistance));
    }else{
     if(!refractDielectric(ray.d,faceNormal,etaIncident,etaTransmitted,direction)){
      // Round-off can only make this branch rare; total internal reflection
      // remains energy conserving if the Fresnel decision reaches it.
      direction=norm(ray.d-faceNormal*(2.f*dot(ray.d,faceNormal)));
     }else if(entering){
      if(mediumCount<media.size())media[mediumCount++]={hit.mat,
          bounceMaterial.refractiveIndex,bounceMaterial.absorptionCoefficient};
     }else if(exitIndex>=0){
      for(unsigned i=unsigned(exitIndex);i+1<mediumCount;++i)media[i]=media[i+1];
      --mediumCount;
     }
    }
   }else if(choice<lobes.reflection+lobes.transmission+lobes.diffuse){
    const V axis=std::abs(n.y)<.9f?V{0,1,0}:V{1,0,0};
    const V tangent=norm(cross(axis,n)),bitangent=norm(cross(n,tangent));
    const float u=random01(),v=random01(),rad=std::sqrt(u),phi=2.f*PI*v;
    direction=norm(tangent*(rad*std::cos(phi))+bitangent*(rad*std::sin(phi))+
                   n*std::sqrt(std::max(0.f,1.f-u)));
    throughput=mul(throughput,base);
   }else break; // Absorbed energy in colored metallic transmission mixtures.
   if(bounce>=2){const float survive=clampf(maxComponent(throughput),.12f,.95f);
    if(random01()>survive)break;
    throughput=throughput/survive;
   }
   const float bias=std::max(.0005f,std::abs(hit.t)*1e-5f);
   ray={hit.p+direction*bias,direction};
   continue;
  }
  const float iorF0=(bounceMaterial.refractiveIndex-1.f)*(bounceMaterial.refractiveIndex-1.f)/
                    ((bounceMaterial.refractiveIndex+1.f)*(bounceMaterial.refractiveIndex+1.f));
  const float f0Level=bounceMaterial.reflectivityOverride
      ?clampf(float(bounceMaterial.reflectivityPercent)*.01f,.0f,.95f):clampf(iorF0,0.f,.95f);
  const V f0=V{f0Level,f0Level,f0Level}*(1.f-metallic)+base*metallic;
  const float specProbability=clampf(maxComponent(f0),.05f,.95f);
  V direction;
  if(random01()<specProbability){
   const V perfect=norm(ray.d-n*(2.f*dot(ray.d,n))),axis=std::abs(perfect.y)<.9f?V{0,1,0}:V{1,0,0};
   const V tangent=norm(cross(axis,perfect)),bitangent=norm(cross(perfect,tangent));const float u=random01(),v=random01(),rad=std::sqrt(u),phi=2.f*PI*v;
   const V jitter=tangent*(rad*std::cos(phi))+bitangent*(rad*std::sin(phi))+perfect*std::sqrt(std::max(0.f,1.f-u));
   direction=norm(perfect*(1.f-roughness*roughness)+jitter*(roughness*roughness));
   if(dot(direction,n)<=.001f)direction=perfect;
   throughput=mul(throughput,f0)/specProbability;
  }else{
   const V axis=std::abs(n.y)<.9f?V{0,1,0}:V{1,0,0},tangent=norm(cross(axis,n)),bitangent=norm(cross(n,tangent));
   const float u=random01(),v=random01(),rad=std::sqrt(u),phi=2.f*PI*v;
   direction=norm(tangent*(rad*std::cos(phi))+bitangent*(rad*std::sin(phi))+n*std::sqrt(std::max(0.f,1.f-u)));
   throughput=mul(throughput,mul(base,oneMinus(f0)))*(1.f-metallic)*
              (1.f/(1.f-specProbability));
  }
  if(bounce>=2){const float survive=clampf(maxComponent(throughput),.12f,.95f);if(random01()>survive)break;throughput=throughput/survive;}
  const float bias=std::max(.0005f,std::abs(hit.t)*1e-5f);
  ray={hit.p+direction*bias,direction};
 }
 return radiance;
}
}
