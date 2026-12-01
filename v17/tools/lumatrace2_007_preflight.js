'use strict';
const assert=require('node:assert/strict');
const matrix=[[1,1,1,1,1,1],[1,1,1,1,1,1],[2,2,1,1,1,1],[2,2,2,2,1,1],[2,2,2,2,2,2]];
const band=a=>!Number.isFinite(a)||a<=.25?0:a<=.5?1:a<=1?2:3;
const level=(b,d2,prev=1,known=false)=>{
 if(!Number.isFinite(d2)||d2<0||b===0||b>3)return 1;
 if(b===3)return 2;
 const t=(b===1?15:60)*(known?(prev===2?1.05:.95):1);
 return d2<t*t?2:1;
};
let cases=0;let state=636007;const rand=()=>{state=(Math.imul(state,1664525)+1013904223)>>>0;return state/4294967296;};
for(let i=0;i<200000;i++){
 const a=rand()*2,d=rand()*3000;
 const ai=[.05,.25,.5,1].filter(x=>a>x).length,di=[5,15,30,60,100].filter(x=>d>=x).length;
 assert.equal(level(band(a),d*d),matrix[ai][di]);cases++;
}
for(const a of [0,.05,.25,.250001,.5,.500001,1,1.000001,2])for(const d of [0,5,14.999,15,30,59.999,60,100,3000]){
 assert.equal(level(band(a),d*d),matrix[[.05,.25,.5,1].filter(x=>a>x).length][[5,15,30,60,100].filter(x=>d>=x).length]);cases++;
}
for(const c of [15,60]){let prev=1;const b=c===15?1:2;const actual=[.94,.96,1,1.04,1.06,1,.96,.94].map(x=>prev=level(b,(c*x)**2,prev,true));assert.deepEqual(actual,[2,2,2,2,1,1,1,2]);}
assert.equal(level(1,NaN),1);assert.equal(level(2,-1),1);
const clamp=(x,a,b)=>Math.max(a,Math.min(x,b));
const cubic=(b,v,c)=>clamp(b.reduce((s,x,i)=>s+x*v[i],0)+27*b[0]*b[1]*b[2]*(c-(v[0]+v[1]+v[2])/3),Math.min(c,...v),Math.max(c,...v));
let maxGap=0;for(let i=0;i<100000;i++){const t=rand(),a=rand(),b=rand();const x=cubic([1-t,t,0],[a,b,rand()],rand()),y=cubic([t,1-t,0],[b,a,rand()],rand());maxGap=Math.max(maxGap,Math.abs(x-y));}assert.ok(maxGap<=1e-12);
for(const n of [0,1,256,1614751,4000000])for(const z of [0,Math.floor(n/2),n]){const higher=Math.floor((n-z)/3);const h=[z,n-z-higher,higher,0,0];assert.equal(h.reduce((a,b)=>a+b,0),n);assert.ok(h.every(x=>x>=0));}
console.log(JSON.stringify({matrixCases:cases,edgeCases:100000,maxGap,transition:'pass',limits:'pass'}));
