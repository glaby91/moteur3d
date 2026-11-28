// LumaTrace2 offline algorithm model; node v17/tools/lumatrace2_preflight.js. No compiler, no GitHub Actions.
function runSimulation(){
 const assert=(q,m)=>{if(!q)throw Error(m);};
 let seed=0x1234abcd;const rnd=()=>((seed=(Math.imul(seed,1664525)+1013904223)>>>0)/4294967296);
 const pop=x=>(x&1)+((x>>>1)&1)+((x>>>2)&1);
 const pack=(o,m,a)=>(o|(m<<26)|(a<<29))>>>0;
 const level=d2=>!Number.isFinite(d2)||d2>=10000?1:d2>=2500?2:d2>=400?3:4;
 const stable=(d2,p)=>{if(!Number.isFinite(d2))return 1;const t=[100,50,20];while(p<4){const x=t[p-1]*.95;if(d2>=x*x)break;p++;}while(p>1){const x=t[p-2]*1.05;if(d2<x*x)break;p--;}return p;};
 // Pass 2: author policy and ABI. No zero/invalid authored value can override a valid forced value.
 let policyCases=0;
 for(const d of [0,10,19.999,20,20.001,49.999,50,50.001,99.999,100,100.001,1000,15000,Infinity,NaN]){
  for(let a=0;a<=4;a++){const x=a===0?level(d*d):a;assert(x>=1&&x<=4,"level range");assert(a===0||x===a,"forced priority");policyCases++;}
 }
 assert(level(10000)===1&&level(2500)===2&&level(400)===3&&level(399.99)===4,"exact boundaries");
 let abiCases=0;
 for(let i=0;i<100000;i++){
  const off=Math.floor(rnd()*((1<<26)-3)),stored=1+Math.floor(rnd()*7),active=Math.floor(rnd()*8)&stored;
  const x=pack(off,stored,active);assert((x&0x03ffffff)===off&&((x>>>26)&7)===stored&&(x>>>29)===active,"descriptor");
  const seen=new Set();for(let k=0;k<3;k++)if(stored&(1<<k)){const id=off+pop(stored&((1<<k)-1));assert(id>=off&&id<off+pop(stored)&&!seen.has(id),"canonical slot");seen.add(id);}
  assert(seen.size===pop(stored),"packed cardinality");abiCases++;
 }
 let p=2;for(let i=0;i<2000;i++){p=stable((100+Math.sin(i)*3)**2,p);assert(p===2,"hysteresis 100 m");}
 // Pass 3: independent JS mirror of the native scheduler. Each sample carries the epoch as an oracle.
 class Model{
  constructor(items){this.items=items;this.valid=[];this.state=[];this.generation=0;this.hasValid=false;this.eyeKnown=false;this.hasAuto=false;this.lastEye=0;this.cursor=0;this.pending=true;this.work=[];this.map=new Map();
   let offset=0;for(const [id,a,x,order] of items){if(a===1)continue;const count=a===0?3:a-1;let mask=0;for(let k=0;k<count;k++)mask|=1<<order[k];this.map.set(id,this.state.length);this.state.push({id,a,x,order,offset,count,mask,fade:[0,0,0],level:1,active:0,weights:0});offset+=count;this.hasAuto||=a===0;}this.valid=new Uint32Array(offset);
  }
  schedule(eye,generation,budget,zero){this.work=[];const changed=this.generation!==generation,moved=this.hasAuto&&(!this.eyeKnown||this.lastEye!==eye),defer=changed&&this.generation!==0;
   if(changed){if(this.hasValid){this.valid.fill(0);for(const c of this.state)c.fade.fill(0);}this.hasValid=false;this.generation=generation;this.cursor=0;}
   if(!changed&&!moved&&!this.pending)return;
   if(!this.state.length){this.pending=false;return;}
   if(moved)for(const c of this.state)if(c.a===0)c.level=this.eyeKnown?stable((c.x-eye)**2,c.level):level((c.x-eye)**2);
   this.eyeKnown=true;this.lastEye=eye;this.pending=defer;
   let ci=this.cursor,next=ci,deferred=false;
   for(let j=0;j<this.state.length;j++,ci=ci+1===this.state.length?0:ci+1){const c=this.state[ci];let active=0,weights=0;
    if(zero(c.id)){c.fade.fill(0);c.active=0;c.weights=0;continue;}
    const target=(c.a===0?c.level:c.a)-1;
    for(let k=0;k<c.count;k++){const corner=c.order[k],bit=1<<corner,slot=c.offset+pop(c.mask&(bit-1));
     if(k<target&&this.valid[slot]!==generation&&!defer){if(this.work.length<budget){assert(!this.valid[slot],"duplicate/old generation");this.work.push(slot);this.valid[slot]=generation;this.hasValid=true;}else{this.pending=true;if(!deferred){next=ci;deferred=true;}}}
     let fade=c.fade[corner];if(this.valid[slot]!==generation)fade=0;else if(k<target){if(fade<8)fade++;if(fade<8)this.pending=true;}else if(fade){fade--;if(fade)this.pending=true;}c.fade[corner]=fade;
     if(this.valid[slot]===generation&&fade){active|=bit;weights|=fade<<(corner*8);}
    }c.active=active;c.weights=weights;
   }this.cursor=next;
  }
  audit(generation,budget,zero){assert(this.work.length<=budget,"work budget");assert(new Set(this.work).size===this.work.length,"duplicate batch");for(const c of this.state){assert((c.active&~c.mask)===0,"active subset");if(zero(c.id))assert(!c.active,"zero group");for(let k=0;k<3;k++){const f=(c.weights>>>(k*8))&255;assert(f<=8,"fade range");if(c.active&(1<<k)){const slot=c.offset+pop(c.mask&((1<<k)-1));assert(this.valid[slot]===generation&&f>0,"stale sample visible");}}}}
 }
 const items=[];for(let i=0;i<8192;i++)items.push([i,i%5,Math.floor(rnd()*200)-100,[i%3,(i+1)%3,(i+2)%3]]);
 const model=new Model(items),zero=id=>((id>>>8)%5===0),noZero=()=>false;
 let frames=0,submitted=0,settledCounts={};
 function step(eye,gen,mask=zero){model.schedule(eye,gen,512,mask);model.audit(gen,512,mask);frames++;submitted+=model.work.length;return model.work.length;}
 function drain(eye,gen,mask=zero){let n=0;do{step(eye,gen,mask);n++;assert(n<200,"nonconvergence");}while(model.pending);return n;}
 settledCounts.far=drain(1000,1);assert(step(1000,1)===0,"warm stationary");
 settledCounts.near=drain(0,1);settledCounts.return=drain(1000,1);
 const before=submitted;drain(0,1);assert(submitted===before,"return cache reuse");
 // New lighting invalidates, changing epochs continuously must never publish old samples.
 for(let g=2;g<=12;g++){assert(step(0,g,noZero)===0,"unstable epoch deferral");assert(model.state.every(c=>c.active===0),"stale on epoch");}
 settledCounts.newEpoch=drain(0,12,noZero);
 assert(step(0,12,noZero)===0,"warm new epoch");
 // Pass 4: interpolation, exact endpoint/centroid constraints and canonical indexed fetch.
 const interp=(w,c,v)=>{const m=Math.min(...w);return 3*m*c+w.reduce((s,x,i)=>s+(x-m)*v[i],0);};
 let interpolationCases=0,edgeError=0,maxError=0;
 for(let i=0;i<100000;i++){
  const a=[rnd(),rnd(),rnd()],sum=a.reduce((x,y)=>x+y),w=a.map(x=>x/sum),c=rnd()*20,v=[rnd()*20,rnd()*20,rnd()*20],y=interp(w,c,v);
  assert(y>=Math.min(c,...v)-1e-10&&y<=Math.max(c,...v)+1e-10,"interpolation overshoot");
  maxError=Math.max(maxError,Math.abs(interp([1/3,1/3,1/3],c,v)-c),...v.map((x,k)=>Math.abs(interp([0,1,2].map(j=>+(j===k)),c,v)-x)));
  const t=rnd();edgeError=Math.max(edgeError,Math.abs(interp([t,1-t,0],c,v)-interp([1-t,t,0],rnd()*20,[v[1],v[0],rnd()*20])));
  const blended=v.map(x=>c+(x-c)*(i%9)/8);assert(Math.abs(interp(w,c,[c,c,c])-c)<1e-10&&Math.abs(interp([1/3,1/3,1/3],c,blended)-c)<1e-10,"fade center");
  interpolationCases++;
 }
 assert(maxError<1e-10&&edgeError<1e-10,"interpolation parity");
 // Pass 5: scene-population benchmark. Real bin counts, synthetic common depth, no geometry projection or GPU.
 const N=1311337,bin=[1013460,214522,76629,6726],automatic=bin[1]+bin[2],forced=bin[3],candidates=automatic+forced,maxSamples=candidates*3;
 const oldExtra=387958,dayOne=398.96155,dayMix=469.2023,nightOne=7840.93595,nightMix=8516.2916;
 const scenario=[1000,100,75,30,10].map(d=>{const extras=automatic*(level(d*d)-1)+forced*3;return {distance_m:d,extra:extras,total:N+extras,delta_vs_old_points_pct:(extras/oldExtra-1)*100,estimated_day_ms:dayOne+(dayMix-dayOne)*extras/oldExtra,estimated_night_ms:nightOne+(nightMix-nightOne)*extras/oldExtra,cold_batches_512:Math.ceil(extras/512),cold_batches_4096:Math.ceil(extras/4096)};});
 assert(scenario[0].extra===20178&&scenario[2].extra===311329&&scenario[3].extra===602480&&scenario[4].extra===893631,"scene count");
 const gpuBytes={center:N*16,map:N*4,state:candidates*8,extra:maxSamples*16,work:4096*8};gpuBytes.total=Object.values(gpuBytes).reduce((x,y)=>x+y,0);
 // Actual interpreted CPU workload: iterate the full candidate population once, not a native performance claim.
 const types=new Uint8Array(candidates);types.fill(4,automatic);const distances=[1000,75,30,10],timings=[];
 for(const d of distances){const t0=Date.now();let acc=0;for(let rep=0;rep<30;rep++)for(let i=0;i<types.length;i++)acc+=(types[i]||level(d*d))-1;
  assert(acc===scenario.find(x=>x.distance_m===d).extra*30,"full population sweep");
  timings.push({distance_m:d,repetitions:30,candidates,elapsed_ms:Date.now()-t0,checksum:acc});
 }
 return {pass2:{policyCases,abiCases,hysteresisOscillations:2000},pass3:{triangles:items.length,candidates:model.state.length,frames,submitted,settledCounts},pass4:{interpolationCases,maxError,edgeError},pass5:{scene:"V17.634",bin,N,automatic,forced,candidates,maxSamples,scenario,gpuBytes,timings,scope:"Real measured area population; synthetic common depths; CPU JavaScript sweep only; not native C++/HLSL or FPS"}};
}
console.log(JSON.stringify(runSimulation(),null,2));
