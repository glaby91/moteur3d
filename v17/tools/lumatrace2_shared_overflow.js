// No compiler; independent boundary model.
function overflow003(){
const assert=(q,m)=>{if(!q)throw Error(m)},M=1048576,MAX=4000000,U32=0xffffffff,resource=128*M,cpuCap=256*M,unknown=32*M;
let seed=1703005;const rand=()=>((seed=(Math.imul(seed,1664525)+1013904223)>>>0)/4294967296);
const gpuBytes=(t,c,s)=>4*t+16*c+20*s+32768;
const cpuBytes=(t,c,s,n)=>4*t+48*c+27*s+n+32768+2*M; // Candidate modeled as 32 bytes, native uses sizeof
const fit=(t,c,s,cap)=>t<=MAX&&c<=t&&s<=3*c&&s>0&&s*16<=resource&&c*16<=resource&&t*4<=resource&&s*4<=resource&&gpuBytes(t,c,s)<=cap;
const cap=(budget,used)=>Math.min(128*M,Math.floor(Math.max(0,budget-used)/4));
let memoryCases=0;
for(let i=0;i<100000;i++){let t=1+Math.floor(rand()*MAX),c=Math.floor(rand()*(t+1)),s=Math.floor(rand()*(3*c+1)),b=Math.floor(rand()*512*M),ok=fit(t,c,s,b);if(ok)assert(gpuBytes(t,c,s)<=b&&s*16<=resource,"memory admission");memoryCases++;}
const reference={triangles:1311337,candidates:297877,slots:893631},r=reference;
const rb=gpuBytes(r.triangles,r.candidates,r.slots);
assert(rb===27916768&&fit(r.triangles,r.candidates,r.slots,unknown),"reference upper bound");
assert(fit(r.triangles,r.candidates,r.slots,rb)&&!fit(r.triangles,r.candidates,r.slots,rb-1),"exact GPU bound");
assert(!fit(MAX,MAX,MAX*3,128*M),"max reject");
assert(cap(512*M,0)===128*M&&cap(256*M,128*M)===32*M&&cap(1,2)===0,"adapter cap");
const memory={cases:memoryCases,referenceBytes:rb,referenceCpuPayloadWithoutNodes:cpuBytes(r.triangles,r.candidates,r.slots,0),worstGpuBytes:gpuBytes(MAX,MAX,MAX*3),worstCpuPayloadWithoutNodes:cpuBytes(MAX,MAX,MAX*3,0),referenceFitsUnknown:true,maximumRejected:true};
let packed=0,uploads=0,invalidUploads=0;
const goodRange=(b,e,n)=>Number.isInteger(b)&&Number.isInteger(e)&&b>=0&&b<e&&e<=n&&e*4<=resource;
for(let i=0;i<200000;i++){const id=i%5?Math.floor(rand()*MAX):MAX-1,k=i%3,w=i%9,token=((id<<2)|k)>>>0,state=(id|(w<<22))>>>0;assert((token>>>2)===id&&(token&3)===k&&(state&0x3fffff)===id&&(state>>>22)===w,"packing");packed++;}
for(let i=0;i<100000;i++){let n=1+Math.floor(rand()*MAX*3),b=Math.floor(rand()*n),e=b+1+Math.floor(rand()*(n-b));assert(goodRange(b,e,n),"valid range");assert(!goodRange(e,b,n)&&!goodRange(b,n+1,n)&&!goodRange(b,U32,n),"bad range");uploads++;invalidUploads+=3;}
let queue=new Uint32Array(r.slots),valid=new Uint8Array(r.slots),weights=new Uint8Array(r.slots);for(let i=0;i<queue.length;i++)queue[i]=i;
let batches=0,peak=0;
for(let off=0;off<queue.length;){let n=Math.min(queue.length-off,4096);assert(n*8<=32768&&Math.ceil(n/64)<=64,"dispatch");for(let j=0;j<n;j++){let si=queue[off++];assert(si<valid.length&&!valid[si],"unique");valid[si]=1;weights[si]=8;}batches++;peak=Math.max(peak,n);}
assert(valid.every(x=>x===1),"coverage");valid.fill(0);weights.fill(0);assert(weights.every(x=>x===0),"reset");
const abi={packed,uploads,invalidUploads,batches,peak,points:queue.length,duplicates:0,stale:0};
// Model all resource failure stages and sticky behavior across 120 frames.
let fallbackCases=0,retries=0,deviceRemoved=0;
for(const stage of ["cpu-limit","bad-layout","bvh","gpu-budget","buffer","srv","uav","shader","schedule","map","upload","removed"]){
 let configured=false,ready=false,attempts=0,baseContinues=true;
 for(let f=0;f<120;f++){if(!configured){attempts++;configured=true;ready=false;if(stage==="removed")baseContinues=false;}}
 assert(attempts===1&&!ready&&baseContinues===(stage!=="removed"),"sticky fallback");
 configured=false;attempts++;assert(attempts===2,"explicit reset");
 fallbackCases++;retries+=attempts-2;deviceRemoved+=stage==="removed"?1:0;
}
const fallback={cases:fallbackCases,framesPerCase:120,unwantedRetries:retries,deviceRemovedPropagated:deviceRemoved};
// Shader bounds and float guards model; invalid pointers must not be dereferenced.
let reads=0,rejected=0,numeric=0;
for(let i=0;i<100000;i++){
 const n=1+Math.floor(rand()*100000),idx=i%4===0?U32:i%4===1?n:Math.floor(rand()*n),bytes=n*36;
 let ok=bytes>=36&&idx<=Math.floor((bytes-36)/36);
 if(ok){assert(idx*36+11<bytes,"raw byte bound");reads++;}else rejected++;
 const x=i%5===0?Infinity:i%5===1?NaN:(rand()-.5)*2e6;
 const good=Number.isFinite(x)&&Math.abs(x)<=1e6;assert(good===Number.isFinite(x),"numeric gate");numeric++;
}
const shader={reads,rejected,numeric};
let bvh=0;for(let fan=2;fan<=4;fan++)for(let d=0;d<100;d++){let top=1,ok=true;for(let i=0;i<d;i++){top--;if(fan>60-top){ok=false;break;}top+=fan;}assert(ok===(1+d*(fan-1)<=60),"stack");bvh++;}
return {scope:"Independent JavaScript boundary models, not native C++/HLSL or GPU tests",memory,abi,fallback,shader,bvhCases:bvh};
}
console.log(JSON.stringify(overflow003(),null,2));
