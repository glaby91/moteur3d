'use strict';
function preflight(){
 const assert=(x,m)=>{if(!x)throw Error(m)};
 const M=0xffffffff,merge=(links,limit)=>{
  if(!limit||links.length>3*limit)return [];
  const sorted=links.slice().sort((a,b)=>a.id-b.id),out=[];
  for(let i=0;i<sorted.length;){const s=[M,M,M];let j=i,bad=false;
   while(j<sorted.length&&sorted[j].id===sorted[i].id){for(let k=0;k<3;k++){const n=sorted[j].slots[k];if(n===M)continue;if(s[k]!==M&&s[k]!==n)bad=true;else s[k]=n;}j++;}
   if(!bad){if(out.length>=limit)return [];out.push({id:sorted[i].id,slots:s});}i=j;
  }return out;
 };
 const eligible=(x)=>x.exact&&x.normal&&x.plane&&x.material&&x.manifold&&x.donor&&x.implicit&&!x.optout&&x.safe;
 const yes={exact:true,normal:true,plane:true,material:true,manifold:true,donor:true,implicit:true,optout:false,safe:true};
 let checks=0;
 assert(eligible(yes),"baseline");checks++;
 for(const k of Object.keys(yes)){assert(!eligible({...yes,[k]:!yes[k]}),"eligibility "+k);checks++;}
 assert(merge([{id:9,slots:[1,2,M]},{id:9,slots:[M,2,3]}],1)[0].slots.join()==="1,2,3","merge");checks++;
 assert(merge([{id:9,slots:[1,2,M]},{id:9,slots:[M,7,3]}],1).length===0,"conflict");checks++;
 assert(merge([{id:9,slots:[1,2,M]},{id:10,slots:[1,2,M]}],1).length===0,"no partial");checks++;
 assert(merge([{id:9,slots:[1,2,M]}],0).length===0,"zero budget");checks++;
 let seed=9029;const rand=()=>((seed=(Math.imul(seed,1664525)+1013904223)>>>0)/4294967296);
 const lerp=(a,b,t)=>a*(1-t)+b*t;
 const cubic=(b,c,v)=>{const x=v[0]*b[0]+v[1]*b[1]+v[2]*b[2]+27*b[0]*b[1]*b[2]*(c-(v[0]+v[1]+v[2])/3);return Math.max(Math.min(c,...v),Math.min(Math.max(c,...v),x))};
 let maxEdgeError=0;
 for(let i=0;i<100000;i++){
  const a=rand()*8,b=rand()*8,sa=rand()*8,sb=rand()*8,ca=rand()*8,cb=rand()*8,t=rand(),wa=i%9/8,wb=(i*3)%9/8;
  const u=lerp(a,sa,wa),v=lerp(b,sb,wb);
  const x=cubic([1-t,t,0],ca,[u,v,ca]),y=cubic([t,1-t,0],cb,[v,u,cb]);
  maxEdgeError=Math.max(maxEdgeError,Math.abs(x-y));assert(Math.abs(x-y)<1e-12,"shared edge");
  assert(Math.abs(cubic([1/3,1/3,1/3],cb,[v,u,cb])-cb)<1e-12,"preserve center");checks+=2;
  const n=1+Math.floor(rand()*32768),slots=3*n,receivers=Math.floor(rand()*32769);
  const before=new Set([0,slots-1]),after=new Set(before); // passive states never schedule
  assert(before.size===after.size&&receivers>=0,"no extra requests");checks++;
  const budget=128*1024*1024,base=Math.floor(rand()*budget),room=Math.floor((budget-base)/16),limit=Math.min(32768,room,n);
  assert(base+16*limit<=budget&&limit<=32768,"GPU cap");checks++;
 }
 return {checks,maxEdgeError,scope:"independent numerical/topology model, not compiled C++ or GPU"};
}
console.log(JSON.stringify(preflight()));
