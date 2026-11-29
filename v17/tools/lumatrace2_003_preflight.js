// LT2.003 independent offline reference model. No renderer, compiler or GPU.
function run(){
 const check=(x,m)=>{if(!x)throw Error(m)};
 let seed=0x1290abcf;const rnd=()=>((seed=(Math.imul(seed,1664525)+1013904223)>>>0)/4294967296);
 const interp=(b,c,v)=>Math.max(Math.min(c,...v),Math.min(Math.max(c,...v),b[0]*v[0]+b[1]*v[1]+b[2]*v[2]+27*b[0]*b[1]*b[2]*(c-(v[0]+v[1]+v[2])/3)));
 let edgeError=0;
 for(let i=0;i<50000;i++){const t=rnd(),a=rnd(),b=rnd(),c=rnd(),d=rnd();edgeError=Math.max(edgeError,Math.abs(interp([t,1-t,0],c,[a,b,rnd()])-interp([1-t,t,0],d,[b,a,rnd()])));}
 check(edgeError<1e-12,'shared edge continuity');
 const key=(x,y,z,axis,mat)=>[x,y,z,axis,mat].join('/');
 check(key(1,2,3,1,2)!==key(1,2,3,2,2),'hard normal');
 check(key(1,2,3,1,2)!==key(1,2,3,1,3),'material boundary');
 check(key(0,0,0,1,2)===key(-0,0,0,1,2),'signed zero');
 const n=128,triangles=[],keys=new Map();
 for(let y=0;y<n;y++)for(let x=0;x<n;x++)for(const tri of [[[x,y],[x+1,y],[x+1,y+1]],[[x,y],[x+1,y+1],[x,y+1]]]){
  const slots=tri.map(([x,y])=>{const k=key(x,y,0,5,0);if(!keys.has(k))keys.set(k,keys.size);return keys.get(k)});
  triangles.push({slots,fade:[0,0,0],target:3,zero:false});
 }
 check(keys.size===16641&&triangles.length===32768,'grid');
 const valid=new Uint32Array(keys.size),cap=512;
 let totalDispatch=0,frames=0,fadeChecks=0,dirtyChecks=0,peakWork=0;
 // Fresh epoch, changed camera target and adaptive-zero groups. Every rebuild
 // recomputes missing work and transition queue, like the production plan.
 for(let epoch=1;epoch<=5;epoch++){
  valid.fill(0);for(const c of triangles)c.fade.fill(0);
  for(let phase=0;phase<3;phase++){
   const jobs=[],queued=new Set();
   for(let i=0;i<triangles.length;i++){
    const c=triangles[i];c.zero=phase===1&&i%13===0;c.target=phase===2?1+(i%3):3;
    if(c.zero){c.fade.fill(0);continue;}
    if(c.slots.slice(0,c.target).some(s=>valid[s]!==epoch))jobs.push(i);
    if(c.fade.some((f,k)=>f!==(k<c.target&&valid[c.slots[k]]===epoch?8:0)))queued.add(i);
   }
   let cursor=0,rounds=0;
   while(cursor<jobs.length||queued.size){
    check(++rounds<1000,'convergence');const work=new Set();
    while(cursor<jobs.length&&work.size<cap){
     const ci=jobs[cursor],c=triangles[ci];let complete=true;
     for(let k=0;k<c.target;k++){const slot=c.slots[k];
      if(valid[slot]===epoch){queued.add(ci);continue;}
      if(work.size>=cap){complete=false;break;}
      check(!work.has(slot),'duplicate sample');work.add(slot);valid[slot]=epoch;queued.add(ci);
     }
     if(complete)cursor++;else break;
    }
    let first=triangles.length,last=0;
    for(const ci of [...queued]){
     const c=triangles[ci];let changing=false;
     check(!c.zero,'masked candidate active');
     for(let k=0;k<3;k++){
      const old=c.fade[k],goal=k<c.target&&valid[c.slots[k]]===epoch?8:0;
      c.fade[k]+=Math.sign(goal-old);changing||=c.fade[k]!==goal;
      check(c.fade[k]>=0&&c.fade[k]<=8,'fade range');
      if(c.fade[k])check(valid[c.slots[k]]===epoch,'stale active sample');
      if(c.fade[k]!==old){first=Math.min(first,ci);last=Math.max(last,ci+1);}
      fadeChecks++;
     }
     if(!changing)queued.delete(ci);
    }
    if(first<last){check(first*16<last*16&&last*16<=triangles.length*16,'dirty bytes');dirtyChecks++}
    peakWork=Math.max(peakWork,work.size);totalDispatch+=work.size;frames++;
   }
   for(const c of triangles)for(let k=0;k<3;k++)check(c.fade[k]===(c.zero||k>=c.target?0:8),'settled transition');
  }
 }
 check(peakWork<=cap&&totalDispatch===keys.size*5,'reuse and budget');
 let priorityChecks=0;
 const bins=Array.from({length:16},()=>[]),seen=new Set();
 for(let i=0;i<300000;i++){const d2=rnd()*10000,h=rnd();const k=Math.min(15,Math.floor(Math.sqrt(d2/(1+3*h))/6.25));bins[k].push(i);priorityChecks++;}
 for(const bin of bins)for(const i of bin){check(!seen.has(i),'duplicate job');seen.add(i);}
 check(seen.size===300000,'lost job');
 const max=4000000;check(max*3*16<2**32&&max*16<2**32&&(max-1)*4+2<2**32&&4096*8===32768,'range');
 return {scope:'Independent model, not C++/HLSL or GPU execution',edgeCases:50000,edgeError,triangles:triangles.length,oldSlots:triangles.length*3,sharedSlots:keys.size,epochs:5,frames,totalDispatch,peakWork,fadeChecks,dirtyChecks,priorityChecks};
}
console.log(JSON.stringify(run(),null,2));
