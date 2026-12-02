function preflight(){
 let seed=505005,checks=0,worst=0;const rand=()=>{seed=(Math.imul(seed,1664525)+1013904223)>>>0;return seed/4294967296;};
 const ck=(v)=>{checks++;if(!v)throw Error("Z Shadow 005 assertion "+checks);};
 const q=(v,r)=>!Number.isFinite(v)?65535:Math.min(65534,Math.max(0,Math.floor(v/r*65535+.5)));
 for(let i=0;i<1000;i++){
   const range=2+rand()*653,depth=rand()*(range-1),code=q(depth,range),decoded=code*range/65535;
   const err=Math.abs(depth-decoded);worst=Math.max(worst,err);ck(err<=range/131070+1e-10);ck(q(decoded,range)===code);ck(q(Infinity,range)===65535);ck(decoded<range);
   const w=[1024,2048,3072,4096][i%4],h=1024,side=512,n=side*side,rows=h+Math.ceil(n/w),index=Math.floor(rand()*n);
   const x=index%w,y=h+Math.floor(index/w);ck(y<rows&&y>=h&&x<w);ck((y-h)*w+x===index);ck(rows*w>=w*h+n);
   const spanX=rand()*900,spanY=rand()*900,pitch=Math.max(60/1024,Math.max(spanX,spanY)/(side-8));ck(spanX/2/pitch<=252+1e-10);ck(spanY/2/pitch<=252+1e-10);
   const a=rand(),b=rand(),blend=e=>{let f=Math.max(0,Math.min(1,(e-2)/8));return a*(1-f)+b*f;};
   ck(blend(2)===a);ck(blend(10)===b);ck(Math.abs(blend(2+1e-7)-a)<=1e-7);ck(Math.abs(blend(10-1e-7)-b)<=1e-7);
   const workers=1+Math.floor(rand()*8),height=64+Math.floor(rand()*2048);let total=0,last=0;
   for(let j=0;j<workers;j++){let first=Math.floor(j*height/workers),end=Math.floor((j+1)*height/workers);ck(first===last&&end>=first);total+=end-first;last=end;}
   ck(total===height&&last===height);
 }
 return {seed:505005,cases:1000,checks,worstQuantizationMetres:worst,scope:"Independent JS packing, bounded-grid, row-partition and transition tests; not native rendering or performance."};
}
const fs=require("node:fs"),path=require("node:path"),src=path.resolve(__dirname,"../../experiments/2026-10-30-cote-ete-gt/native_v14/src");
const read=p=>fs.readFileSync(p,"utf8");
const h=read(path.join(src,"m3d_zshadow005.h")),dx=read(path.join(src,"m3d_directx11.cpp")),hs=read(path.join(src,"m3d_directx11_raster_shader.h")),vk=read(path.resolve(__dirname,"../vulkan/m3d_vulkan.cpp")),gs=read(path.resolve(__dirname,"../vulkan/shaders/raster.frag")),opt=read(path.join(src,"m3d_escargot_projected_d3d11.h"));
for(const [v,need] of [[h,"M3D_ZSHADOW_DEPTH_BITS"],[dx,"DXGI_FORMAT_R16_UNORM"],[hs,"zShadow005GlobalVisibility"],[vk,"VK_FORMAT_R16_UNORM"],[gs,"zShadow005GlobalVisibility"],[opt,"std::string(dx11::shaders::raster::kShader)+dx11::shaders::raster::kShadow005Continuation"],[dx,"cb.zShadowDualUp[3]=shadowDepthScale_"],[vk,"f.shadowDualUp[3]=shadowDepthScale_"]])if(!v.includes(need))throw Error("Missing "+need);
for(const m of hs.matchAll(/inline constexpr char \w+\[\] = R"\(([\s\S]*?)\)";/g))if(m[1].length>16000)throw Error("MSVC raw shader literal too long");
console.log(JSON.stringify(preflight(),null,2));
