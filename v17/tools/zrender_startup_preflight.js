function preflight(){
 let seed=537049,checks=0;const rand=()=>{seed^=seed<<13;seed^=seed>>>17;seed^=seed<<5;return(seed>>>0)/4294967296};const int=n=>Math.floor(rand()*n);const ck=(b,msg)=>{checks++;if(!b)throw Error(msg+" #"+checks)};const groups={};const run=(name,fn)=>{const before=checks;for(let i=0;i<200;i++)fn(i);groups[name]={cases:200,checks:checks-before}};
 let reused=0,allReused=0,failures=0,cold=0,maxCache=0,avoidedTexels=0,maxDiff=0;
 run("scene_switch_and_failure",i=>{
   let state=null,oracle=null;
   for(let j=0;j<20;j++){
     let identity=j===0?i+1:(rand()<.78?i+1:rand()<.5?0:i+1001),rev=rand()<.8?1:2,ptr=identity%7,count=100+identity%3,compact=!!int(2),disabled=rand()<.08,fail=rand()<.1;
     const now={identity,rev,ptr,count,compact};
     const same=!!state&&state.identity!==0&&state.identity===identity&&state.rev===rev&&state.ptr===ptr&&state.count===count;
     const reuseColor=same&&!disabled,reuseAll=reuseColor&&state.compact===compact;
     const valid=!!oracle&&identity!==0&&JSON.stringify([identity,rev,ptr,count])===JSON.stringify([oracle.identity,oracle.rev,oracle.ptr,oracle.count]);
     ck(reuseColor===(valid&&!disabled),"colour cache key");ck(reuseAll===(valid&&!disabled&&oracle.compact===compact),"all texture key");
     if(reuseColor){reused++;ck(identity!==0,"nonzero identity");}else cold++;
     if(reuseAll)allReused++;
     state=null;oracle=null;if(fail){failures++;ck(state===null,"failed rebuild invalid");}else {state=now;oracle={...now};ck(state.rev===rev&&state.compact===compact,"publish only success");}
   }
 });
 run("texture_mapping_and_budget",i=>{
   const n=1+int(256),side=[256,512,1024,2048][int(4)],rough=Array.from({length:n},()=>rand()<.45),normal=Array.from({length:n},()=>rand()<.45);
   const defaultRough=rough.some(x=>!x);let nr=defaultRough?1:0,nn=0;
   const rl=rough.map(x=>x?++nr:-1),nl=normal.map(x=>x?++nn:0);
   const actualN=Math.max(1,nn);ck(nr>=1&&nr<=n,"rough array range");ck(actualN>=1&&actualN<=n,"normal array range");
   let texels=0;for(let s=side;s>0;s>>=1)texels+=s*s;const compactBytes=texels*(4*n+4*actualN+nr),baseBytes=9*n*texels;ck(compactBytes<=baseBytes,"compact memory never larger");
   for(let m=0;m<n;m++){
     ck(Math.abs(rl[m])>=1&&Math.abs(rl[m])<=nr,"rough layer");ck(nl[m]>=0&&nl[m]<=actualN,"normal layer");
     ck((rl[m]>0)===rough[m]&&(nl[m]>0)===normal[m],"authored flag unchanged");
   }
   avoidedTexels+=texels*n;
 });
 run("shader_key_and_cache_budget",i=>{
   // Independent model of a length-prefixed key (null/empty distinguished).
   const enc=x=>x===null?"N;":typeof x==="string"?`S${x.length}:${x}`:Array.isArray(x)?`A${x.length}:${x.map(enc).join("")}`:`I${x};`;
   let a=["source\\0"+i,"name","CSMain","cs_5_0",1,0,[["A","1"],["B","2"]]];
   const variants=[["source"+i,1],["other",1],["OtherEntry",2],["cs_4_0",3],[2,4],[1,5],[[["A","1"],["B","3"]],6]];
   const k=enc(a);ck(k===enc(JSON.parse(JSON.stringify(a))),"same signature");
   for(let j=0;j<variants.length;j++){let b=JSON.parse(JSON.stringify(a));b[j]=variants[j][0];ck(k!==enc(b),"changed field");}
   ck(enc([["AB","C"]])!==enc([["A","BC"]]),"macro boundaries");ck(enc([null])!==enc([""]),"null marker");
   let cache=new Map(),used=0;const limit=32*1024*1024;
   for(let j=0;j<30;j++){const cost=1+int(12*1024*1024),id="S"+int(15),ok=rand()>.15;const hit=cache.has(id);
     if(!hit&&ok&&cost<=limit){if(used>limit-cost){cache.clear();used=0;}cache.set(id,cost);used+=cost;}
     ck(used<=limit&&used===Array.from(cache.values()).reduce((x,y)=>x+y,0),"cache budget");if(!ok&&!hit)ck(!cache.has(id),"failure not cached");maxCache=Math.max(maxCache,used);
   }
 });
 run("lighting_cull_and_alpha",i=>{
   const radius=rand()*50+.001;
   for(let j=0;j<24;j++){
     const x=(rand()*2-1)*radius*1.1,y=(rand()*2-1)*radius*1.1,z=(rand()*2-1)*radius*1.1;
     const ds=x*x+y*y+z*z,dist=Math.sqrt(ds),eligible=!!int(2),ny=y;
     const original=dist<radius&&dist>.0001?Math.pow(1-dist/radius,2)*(Math.max(0,ny/dist)+(eligible?.5:0)):0;
     const optimized=radius<=0||Math.max(Math.abs(x),Math.abs(y),Math.abs(z))>radius||ds>=radius*radius||ds<=1e-8||(!eligible&&ny<=0)?0:Math.pow(1-Math.sqrt(ds)/radius,2)*(Math.max(0,ny/dist)+(eligible?.5:0));
     const delta=Math.abs(original-optimized);maxDiff=Math.max(maxDiff,delta);ck(delta<1e-12,"conservative light cull");
   }
   const t=i%5===0?1:rand(),alpha=1-t;ck(alpha>=0&&alpha<=1,"authored opacity");if(t===1)ck(alpha===0,"fully transparent no artificial veil");
 });
 run("quality_and_descriptor_bounds",i=>{
   const req=[1,2,4,8][int(4)],supported=1|(int(2)*2)|(int(2)*4)|(int(2)*8),actual=[8,4,2,1].find(x=>x<=req&&(supported&x));ck(actual<=req&&!!(supported&actual),"MSAA device cap");
   const aniso=[1,2,4,8,16][int(5)],cap=1+rand()*15;ck(Math.min(aniso,cap)<=cap&&Math.min(aniso,cap)<=aniso,"anisotropy cap");
   const total=int(450),lights=Math.min(256,total);ck(lights<=256&&lights<=total,"light capacity");for(const index of [0,63,64,102,255])ck(5*256*16+index*16+16<=24576,"std430 bounds");
   const rise=rand()*10,set=rise+.5+rand()*(23.5-rise-.5),h=rand()*24,day=h>=rise&&h<set?Math.sin(Math.PI*(h-rise)/(set-rise)):0;ck(Number.isFinite(day)&&day>=0&&day<=1,"solar daylight");
   const step=[1,5,15,30,60,120][int(6)]/60,shadow=Math.floor(h/step)*step;ck(shadow<=h+1e-12&&h-shadow<step+1e-12,"shadow bin");
 });
 return {seed:537049,cases:1000,checks,groups,modeledTransitions:4000,reusedColor:reused,reusedAll:allReused,coldOrChanged:cold,simulatedFailures:failures,maxShaderCachePayloadBytes:maxCache,modeledColorTexels:avoidedTexels,maxLightDifference:maxDiff,scope:"Independent deterministic model; no native, GPU, actual performance or full-engine test."};
}
console.log(JSON.stringify(preflight(),null,2));
