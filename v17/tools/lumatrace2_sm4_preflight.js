// Independent bounds model, native WARP parity remains mandatory.
function sim(){
 const A=(x,m)=>{if(!x)throw Error(m)};let seed=19;const r=()=>((seed=(Math.imul(seed,1664525)+1013904223)>>>0)/4294967296);
 let cases=0,rejected=0;const max=12000000;
 for(let i=0;i<100000;i++){
  const count=1+Math.floor(r()*max),idx=i%3===0?count:i%3===1?0xffffffff:Math.floor(r()*count);
  const ok=idx<count&&idx<max;
  if(ok)A(idx*36+11<count*36&&idx*36+11<0xffffffff,"vertex bytes");else rejected++;
  const sampleCount=1+Math.floor(r()*max),si=i%4===0?sampleCount:Math.floor(r()*sampleCount);
  const ownerCount=1+Math.floor(r()*4000000),owner=i%5===0?ownerCount:Math.floor(r()*ownerCount),w=i%11;
  const valid=si<sampleCount&&owner<ownerCount&&w<=8;
  if(valid)A(si*16+15<sampleCount*16&&owner*16+15<ownerCount*16,"sample and owner");
  cases++;
 }
 return {cases,rejected,scope:"numeric simulation only; no native shader execution"};
}
console.log(JSON.stringify(sim()));
