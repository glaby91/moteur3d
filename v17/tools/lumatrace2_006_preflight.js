// LT2.006 Stage A/B independent executable models. Run: node v17/tools/lumatrace2_006_preflight.js
function preflight006(){
 const assert=(x,m)=>{if(!x)throw Error(m)};
 let seed=1706006;
 const rnd=()=>((seed=(Math.imul(seed,1664525)+1013904223)>>>0)/4294967296);
 // Pass 1: ABI / resource boundaries. Models the concrete sizes and limits.
 const abi={params:16+256*32+5*16+64*16+16+512*4,indexMax:16384*8*4};
 assert(abi.params===11376&&abi.params<=65536&&abi.indexMax===524288,"ABI");
 let budgets=0,globalAccepted=0;
 for(let k=0;k<100000;k++){
  const t=1+Math.floor(rnd()*4000000),c=Math.floor(rnd()*t),s=Math.floor(rnd()*3*c),nodes=Math.floor(rnd()*t);
  // sizeof(Candidate) modeled conservatively as 40; native uses sizeof.
  const base=t*4+c*(40+16+4)+27*s+nodes+32768+2097152,scratch=t*3*24,cap=268435456;
  if(base<=cap&&scratch<=cap-base){assert(base+scratch<=cap,"CPU overflow");globalAccepted++}
  assert(t*3*36<4294967296&&s*16<4294967296,"GPU offset");
  budgets++;
 }
 // Pass 2: actual global vs group-local edge alias model; permuted IDs.
 const tris=[];
 for(let y=0;y<32;y++)for(let x=0;x<32;x++){
  tris.push([[x,y],[x+1,y],[x,y+1]],[[x+1,y],[x+1,y+1],[x,y+1]]);
 }
 for(let i=tris.length-1;i>0;i--){const j=Math.floor(rnd()*(i+1));[tris[i],tris[j]]=[tris[j],tris[i]]}
 function slots(mesh,global){
  const parent=Array.from({length:mesh.length*3},(_,i)=>i),map=new Map();
  function find(i){while(parent[i]!==i){parent[i]=parent[parent[i]];i=parent[i]}return i}
  function join(i,j){i=find(i);j=find(j);parent[Math.max(i,j)]=Math.min(i,j)}
  for(let i=0;i<mesh.length;i++)for(let k=0;k<3;k++){
   const a=mesh[i][k].join(","),b=mesh[i][(k+1)%3].join(",");
   if(a===b)continue;
   const key=(global?"":(i>>8)+":")+[a,b].sort().join("|");
   const q=map.get(key)||[];q.push([i,k,a,b]);map.set(key,q);
  }
  let joined=0;
  for(const q of map.values())if(q.length===2){
   const [[i,k,a,b],[j,l,c,d]]=q;
   if(i===j||a!==d||b!==c)continue;
   join(i*3+k,j*3+(l+1)%3);join(i*3+(k+1)%3,j*3+l);joined++;
  }
  return {unique:new Set(parent.map((_,i)=>find(i))).size,joined};
 }
 const local=slots(tris,false),global=slots(tris,true);
 assert(global.unique===1089&&global.unique<=local.unique,"global topology");
 const nonManifold=slots([[[0,0],[1,0],[0,1]],[[1,0],[1,1],[0,1]],[[1,0],[1,1],[0,1]]],true);
 assert(nonManifold.unique===9,"ambiguous edge");
 // Pass 3: conservative light index, 131 sources, bit ordering, no omission.
 const lights=Array.from({length:131},()=>({p:[rnd()*64,rnd()*64,rnd()*12],r:1+rnd()*6,active:rnd()>.1}));
 let samples=0,tests=0,falseNegatives=0,visits=0,regions=0;
 function included(box,l){if(!l.active)return false;let d2=0;for(let k=0;k<3;k++){const d=Math.max(0,box.lo[k]-l.p[k],l.p[k]-box.hi[k]);d2+=d*d}return d2<=(l.r+1e-3)**2}
 function unpack(words){const out=[];for(let w=0;w<words.length;w++){let bits=words[w]>>>0;while(bits){const low=(bits&-bits)>>>0,i=31-Math.clz32(low);out.push(w*32+i);bits=(bits&(bits-1))>>>0}}return out}
 for(let i=0;i<1024;i++){
  const x=(i%32)*2,y=Math.floor(i/32)*2,z=rnd()*10;const box={lo:[x,y,z],hi:[x+2,y+2,z+2]};
  const expected=[],mask=new Uint32Array(8);
  lights.forEach((l,j)=>{if(included(box,l)){expected.push(j);mask[j>>5]|=1<<(j&31)}});
  const got=unpack(mask);assert(JSON.stringify(got)===JSON.stringify(expected),"bit order");
  visits+=got.length;regions++;
  const set=new Set(got);
  for(let s=0;s<100;s++){
   const p=box.lo.map((v,k)=>v+rnd()*(box.hi[k]-v));samples++;
   lights.forEach((l,j)=>{tests++;if(l.active&&p.reduce((d,v,k)=>d+(v-l.p[k])**2,0)<l.r*l.r&&!set.has(j))falseNegatives++});
  }
 }
 assert(falseNegatives===0,"conservative culling");
 const all=new Uint32Array(8);all.fill(0xffffffff);assert(unpack(all).length===256&&unpack(all)[255]===255,"full capacity");
 // Pass 4: retained samples / camera selection and epochs.
 const valid=new Uint8Array(10000),weight=new Uint8Array(10000);let submitted=0,duplicates=0;
 for(let epoch=0;epoch<3;epoch++){
  valid.fill(0);weight.fill(0);
  for(let selection=0;selection<10;selection++){
   const demand=new Set(Array.from({length:1000},()=>Math.floor(rnd()*valid.length)));
   const todo=[...demand].filter(i=>!valid[i]);
   for(let off=0;off<todo.length;off+=512)for(const si of todo.slice(off,off+512)){if(valid[si])duplicates++;valid[si]=1;submitted++}
   for(let f=0;f<8;f++)for(let j=0;j<valid.length;j++)if(valid[j]&&weight[j]<8)weight[j]++;
   assert(valid.every((v,j)=>weight[j]===(v?8:0)),"retain valid on camera change");
  }
 }
 assert(duplicates===0,"duplicates");
 // Pass 5: continuity of shared-edge reconstruction with distinct face centers.
 let maxGap=0,edgeCases=0;
 function interp(w,c,v){const linear=w.reduce((s,x,i)=>s+x*v[i],0),mean=v.reduce((s,x)=>s+x,0)/3;return Math.max(Math.min(c,...v),Math.min(Math.max(c,...v),linear+27*w[0]*w[1]*w[2]*(c-mean)))}
 for(let i=0;i<100000;i++){
  const t=rnd(),a=rnd()*4,b=rnd()*4,c=rnd()*4,d=rnd()*4;
  maxGap=Math.max(maxGap,Math.abs(interp([0,t,1-t],c,[rnd()*4,a,b])-interp([t,0,1-t],d,[a,rnd()*4,b])));edgeCases++;
 }
 assert(maxGap<1e-12,"shared edge");
 return {scope:"Independent executable JavaScript models; no native build or GPU test",abi,budgets,globalAccepted,topology:{triangles:tris.length,local,global,nonManifold},index:{regions,samples,tests,falseNegatives,visits,meanLights:visits/regions},cache:{submitted,duplicates,epochs:3},continuity:{edgeCases,maxGap}};
}
console.log(JSON.stringify(preflight006(),null,2));
