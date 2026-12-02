function runModels(){
    let seed=537054,checks=0;const groups={};
    const rnd=()=>{seed=(Math.imul(seed,1664525)+1013904223)>>>0;return seed>>>8;};
    const check=v=>{checks++;if(!v)throw Error("model assertion "+checks);};
    const group=(name,fn)=>{const a=checks;for(let i=0;i<200;i++)fn(i);groups[name]={cases:200,checks:checks-a};};
    const f=Math.fround;
    group("quality_bit_roundtrip",()=>{const q=[1,2,4,8][rnd()%4],a=[1,2,4,8,16][rnd()%5],lod=50+rnd()%151,c=rnd()%2,d=rnd()%2;const bits=BigInt(q)|(BigInt(a)<<8n)|(BigInt(lod)<<16n)|(BigInt(c)<<32n)|(BigInt(d)<<33n);check(Number(bits&255n)===q);check(Number((bits>>8n)&255n)===a);check(Number((bits>>16n)&65535n)===lod);check(Number((bits>>32n)&1n)===c);check(Number((bits>>33n)&1n)===d);});
    group("reference_light_selection",i=>{const n=i<5?[0,1,255,256,257][i]:rnd()%700;const src=Array.from({length:n},(_,id)=>({id,exterior:!!(rnd()&4),visible:!!(rnd()&8)}));const order=src.filter(x=>x.exterior).concat(src.filter(x=>!x.exterior));let legacy=[],count=0;for(const x of order){if(count>=256)continue;++count;if(x.visible)legacy.push(x.id);}const next=order.slice(0,256).filter(x=>x.visible).map(x=>x.id);check(JSON.stringify(legacy)===JSON.stringify(next));check(next.length<=256);check(order.slice(0,256).length===Math.min(n,256));});
    group("light_packing",()=>{let p=Array.from({length:12},()=>f((rnd()%65536-32768)/17)),scale=f((rnd()%1000)/1000);let old=[p[0],p[1],p[2],p[3],f(p[4]/255),f(p[5]/255),f(p[6]/255),f(p[7]*scale),p[8],p[9],p[10],p[11]];let next=[...p.slice(0,4),...p.slice(4,7).map(x=>f(x/255)),f(p[7]*scale),...p.slice(8)];for(let j=0;j<12;j++)check(Object.is(old[j],next[j]));});
    group("texture_identity_and_modes",i=>{const a=[rnd()%4,rnd()%4,rnd()%4,rnd()%4];const b=i%3===0?a.slice():[rnd()%4,rnd()%4,rnd()%4,rnd()%4];const complete=!!(rnd()&16),disabled=!!(rnd()&32),old=!!(rnd()&64),now=!!(rnd()&128);const prev=a[0]===b[0]&&a[1]===b[1]&&a[2]!==0&&a[2]===b[2]&&a[3]===b[3];const next=a.every((x,j)=>x===b[j])&&a[2]!==0;check(prev===next);const color=next&&complete&&!disabled,all=color&&old===now;check(color===(prev&&complete&&!disabled));check(!all||color);check(all===(prev&&complete&&!disabled&&old===now));});
    group("transition_failure_and_pending",()=>{let key=1+(rnd()%99),revision=1,valid=true;for(let j=0;j<12;j++){const next=(valid&&(rnd()&32))?key:1+(rnd()%99),nextRev=(rnd()&64)?revision:revision+1,pending=!!(rnd()&128),failure=!!(rnd()&256);const hit=valid&&key===next&&revision===nextRev;const before=[key,revision,valid];if(!hit&&!pending){valid=false;key=0;revision=0;if(!failure){key=next;revision=nextRev;valid=true;}}check(!valid||key!==0);if(hit||pending)check(JSON.stringify(before)===JSON.stringify([key,revision,valid]));else check(valid===!failure);}});
    return {seed:537054,cases:1000,checks,groups,scope:"Independent JS models, not native C++ execution, GPU rendering, or measured performance"};
}
console.log(JSON.stringify(runModels(),null,2));

function telemetryModel(){
 let seed=537055,assertions=0;
 const rand=()=>{seed=(Math.imul(seed,1664525)+1013904223)>>>0;return seed>>>8;};
 const check=(v)=>{assertions++;if(!v)throw Error("light reference telemetry assertion "+assertions);};
 for(let i=0;i<1000;i++){
   const n=i<7?[0,1,63,64,255,256,257][i]:rand()%1025;
   const source=Array.from({length:n},(_,id)=>({id,exterior:!!(rand()&4),visible:i%5===0?false:i%5===1?true:!!(rand()&8)}));
   const order=source.filter(x=>x.exterior).concat(source.filter(x=>!x.exterior));
   let reference=0,submitted=[];for(const x of order){if(reference>=256)continue;++reference;if(x.visible)submitted.push(x.id);}
   const capped=order.slice(0,256);const actual=capped.filter(x=>x.visible).map(x=>x.id);
   check(reference===capped.length);check(reference===Math.min(n,256));check(actual.length<=reference);check(JSON.stringify(actual)===JSON.stringify(submitted));check(i%5!==0||actual.length===0);check(i%5!==1||actual.length===reference);
 }
 return {cases:1000,assertions,scope:"Independent JS telemetry model; not native engine execution"};
}
const fs=require('node:fs');
const path=require('node:path');
const src=path.resolve(__dirname,'../../experiments/2026-10-30-cote-ete-gt/native_v14/src/');
const dx=fs.readFileSync(path.join(src,'m3d_directx11.cpp'),'utf8');
const lights=fs.readFileSync(path.join(src,'m3d_raster_lights.h'),'utf8');
const declaration='const uint32_t dxLightReferenceCount=raster_lights::forEachReference(';
const usages=['nativeStats->dxLightReferenceCount=dxLightReferenceCount;','slot.submitted.dxLightReferenceCount=dxLightReferenceCount;'];
if(!dx.includes(declaration)||usages.some(s=>!dx.includes(s)||dx.indexOf(s)<dx.indexOf(declaration))||!lights.includes('return referenceCount;'))throw Error('Missing raster reference telemetry declaration/return or consumer');
console.log(JSON.stringify(telemetryModel(),null,2));
