'use strict';
// Independent model only; native GPU timing and image quality require A/B.
const assert=require('node:assert/strict');
const N=4096,budget=128,epochs=4;
let seed=808;const rand=()=>((seed=(Math.imul(seed,1664525)+1013904223)>>>0)/4294967296);
let evaluations=0,frames=0,checks=0,activeOld=0,activeNew=0,reactivations=0,maxFade=0;
for(let ep=0;ep<epochs;ep++){
 const valid=new Uint8Array(N),w=new Uint8Array(N),oldW=new Uint8Array(N),seen=new Uint8Array(N);
 let last=new Set();
 for(let step=0;step<50;step++){
  const wanted=new Set();
  for(let k=0;k<500;k++)wanted.add(Math.floor(rand()*N));
  if(step%4===3)for(const x of last)wanted.add(x);
  if(step%10===9)wanted.clear();
  for(const x of wanted)if(valid[x]&&!last.has(x))reactivations++;
  const queue=[...wanted].filter(x=>!valid[x]);
  for(let frame=0;frame<Math.ceil(queue.length/budget)+8;frame++){
   for(const x of queue.slice(frame*budget,(frame+1)*budget)){
    assert.ok(!valid[x]&&!seen[x]);valid[x]=seen[x]=1;evaluations++;
   }
   let an=0,ao=0;
   for(let i=0;i<N;i++){
    const goal=valid[i]&&wanted.has(i)?8:0,oldGoal=valid[i]?8:0;
    const prev=w[i];w[i]+=Math.sign(goal-w[i]);oldW[i]+=Math.sign(oldGoal-oldW[i]);
    assert.ok(w[i]<=8&&(!w[i]||valid[i]));maxFade=Math.max(maxFade,Math.abs(w[i]-prev));checks++;
    an+=w[i]>0;ao+=oldW[i]>0;
   }
   frames++;activeOld+=ao;activeNew+=an;
  }
  for(let i=0;i<N;i++)assert.equal(w[i],wanted.has(i)?8:0);
  last=wanted;
 }
}
assert.equal(maxFade,1);
console.log(JSON.stringify({epochs,selections:epochs*50,frames,slotFrameChecks:checks,evaluations,cacheReactivations:reactivations,meanActiveLegacy:activeOld/frames,meanActiveP4:activeNew/frames,reductionPct:100*(1-activeNew/activeOld),maxFade}));
