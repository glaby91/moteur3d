// Independent numerical model; node v17/tools/lumatrace2_shared_edges_preflight.js
function preflight(){
const assert=(x,m)=>{if(!x)throw Error(m)};
let seed=1703003;const rnd=()=>((seed=(Math.imul(seed,1664525)+1013904223)>>>0)/4294967296);
const sub=(a,b)=>a.map((v,i)=>v-b[i]),dot=(a,b)=>a.reduce((s,v,i)=>s+v*b[i],0),cross=(a,b)=>[a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]],norm=a=>Math.sqrt(dot(a,a)),unit=a=>a.map(v=>v/norm(a)),eq=(a,b)=>a.every((v,i)=>v===b[i]);
function mesh(tris){
 const root=Array.from({length:tris.length*3},(_,i)=>i),find=i=>{while(root[i]!==i){root[i]=root[root[i]];i=root[i]}return i},join=(i,j)=>{i=find(i);j=find(j);root[Math.max(i,j)]=Math.min(i,j)};
 const edges=new Map();
 for(let i=0;i<tris.length;i++){const t=tris[i];for(let k=0;k<3;k++){const a=t.v[k],b=t.v[(k+1)%3];if(eq(a,b))continue;let key=[JSON.stringify(a),JSON.stringify(b)].sort().join("|");key=(t.id>>8)+":"+key;const q=edges.get(key)||[];q.push([i,k]);edges.set(key,q)}}
 for(const q of edges.values())if(q.length===2){const [[i,k],[j,l]]=q,a=tris[i],b=tris[j],k1=(k+1)%3,l1=(l+1)%3;if(i===j||a.n!==3||b.n!==3||a.mat!==b.mat||!eq(a.v[k],b.v[l1])||!eq(a.v[k1],b.v[l])||!eq(a.normals[k],b.normals[l1])||!eq(a.normals[k1],b.normals[l]))continue;
 const f=cross(sub(a.v[1],a.v[0]),sub(a.v[2],a.v[0])),g=cross(sub(b.v[1],b.v[0]),sub(b.v[2],b.v[0]));if(norm(f)<=1e-10||norm(g)<=1e-10||dot(unit(f),unit(g))<=.999999||Math.abs(dot(unit(f),sub(b.v[0],a.v[0])))>=1e-5||Math.abs(dot(unit(g),sub(a.v[0],b.v[0])))>=1e-5)continue;
 join(i*3+k,j*3+l1);join(i*3+k1,j*3+l);}
 const slots=tris.map((t,i)=>[0,1,2].map(k=>find(i*3+k)));return {slots,unique:new Set(slots.flat()).size};
}
const normal=[0,0,1],mk=(id,v,extra={})=>({id,v,n:3,mat:1,normals:[normal,normal,normal],...extra});
const a=mk(0,[[0,0,0],[1,0,0],[0,1,0]]),b=mk(1,[[1,0,0],[1,1,0],[0,1,0]]);
const pair=mesh([a,b]);assert(pair.unique===4&&pair.slots[0][1]===pair.slots[1][0]&&pair.slots[0][2]===pair.slots[1][2],"topology positive");
const rejects=[{...b,mat:2},{...b,n:2},{...b,id:256},{...b,normals:[[0,1,0],normal,normal]}, {...b,v:[[1,0,0],[1,1,1],[0,1,0]]},{...b,v:[[1,0,0],[0,1,0],[1,1,0]]},{...b,v:[[1.00001,0,0],[1,1,0],[0,1,0]]}];
rejects.forEach(x=>assert(mesh([a,x]).unique===6,"topology barrier"));
assert(mesh([a,b,{...b,id:2,n:1}]).unique===9,"nonmanifold within group");
assert(mesh([a,mk(1,[[0,0,0],[-1,0,0],[0,-1,0]])]).unique===6,"point only");
const pass1={cases:10,positiveUnique:pair.unique,barriers:9};
function interp(w,c,v){let blend=w.reduce((s,x,i)=>s+x*v[i],0),mean=v.reduce((s,x)=>s+x,0)/3;return Math.max(Math.min(c,...v),Math.min(Math.max(c,...v),blend+27*w[0]*w[1]*w[2]*(c-mean)))}
let oldGap=0,newGap=0,maxGap=0,centerErr=0,edgeCases=0;
for(let i=0;i<100000;i++){const t=rnd(),c1=rnd()*4,c2=rnd()*4,s0=rnd()*4,s1=rnd()*4,f0=rnd()*4,f1=rnd()*4,w0=Math.floor(rnd()*9)/8,w1=Math.floor(rnd()*9)/8;
 const x=f0+(s0-f0)*w0,y=f1+(s1-f1)*w1;
 const z1=interp([0,t,1-t],c1,[rnd()*4,x,y]),z2=interp([t,0,1-t],c2,[x,rnd()*4,y]);
 const gap=Math.abs(z1-z2);newGap+=gap;maxGap=Math.max(maxGap,gap);
 oldGap+=Math.abs(interp([0,t,1-t],c1,[c1,c1+(s0-c1)*w0,c1+(s1-c1)*w1])-interp([t,0,1-t],c2,[c2+(s0-c2)*w0,c2,c2+(s1-c2)*w1]));
 centerErr=Math.max(centerErr,Math.abs(interp([1/3,1/3,1/3],c1,[x,y,c2])-c1));edgeCases++;}
assert(maxGap<1e-12&&centerErr<1e-12,"edge and center invariants");
const pass2={edgeCases,oldMeanGap:oldGap/edgeCases,newMeanGap:newGap/edgeCases,maxGap,centerErr};
// Union of requests across the two faces; budget, cache epoch, fade and zero groups.
const groups=128,aliases=Array.from({length:groups},(_,i)=>[[4*i,4*i+1,4*i+2],[4*i+1,4*i+3,4*i+2]]);
let valid=new Uint32Array(groups*4),fade=new Uint8Array(groups*4),epoch=0,submitted=0,legacyRequests=0,frames=0,peak=0;
for(let e=1;e<=50;e++){
 epoch=e;valid.fill(0);fade.fill(0);
 for(let change=0;change<4;change++){
  const demand=new Set();let original=0;
  for(let g=0;g<groups;g++){if((g+e)%11===0)continue;for(let f=0;f<2;f++){let n=Math.floor(rnd()*4);for(let k=0;k<n;k++){demand.add(aliases[g][f][k]);original++}}}
  assert(demand.size<=original,"never more requests");legacyRequests+=original;
  let pending=[...demand].filter(i=>valid[i]!==epoch),offset=0,round=0;
  do{const work=pending.slice(offset,offset+64);offset+=work.length;peak=Math.max(peak,work.length);assert(new Set(work).size===work.length&&work.length<=64,"budget/unique");
   for(let i of work){assert(valid[i]!==epoch,"duplicate in epoch");valid[i]=epoch;submitted++}
   for(let i=0;i<fade.length;i++){const goal=demand.has(i)&&valid[i]===epoch?8:0;if(fade[i]<goal)fade[i]++;else if(fade[i]>goal)fade[i]--;assert(fade[i]<=8&&(!fade[i]||valid[i]===epoch),"stale fade");}
   frames++;round++;assert(round<100,"convergence");
  }while(offset<pending.length||fade.some((v,i)=>v!==(demand.has(i)?8:0)));
  assert([...demand].every(i=>valid[i]===epoch),"settled coverage");
 }
}
const pass3={epochs:50,selectionChanges:200,frames,submitted,legacyRequests,peak,stale:0,duplicate:0};
const grid=[];
for(const n of [8,16,32,64,128]){
 let tr=[];for(let y=0;y<n;y++)for(let x=0;x<n;x++){let i=tr.length;tr.push(mk(i,[[x,y,0],[x+1,y,0],[x,y+1,0]]),mk(i+1,[[x+1,y,0],[x+1,y+1,0],[x,y+1,0]]));}
 const t0=Date.now(),m=mesh(tr),old=tr.length*3,oldBytes=tr.length*8+old*16+tr.length*4,newBytes=tr.length*16+m.unique*20+tr.length*4;
 assert(m.unique<=old&&m.unique>=(n+1)**2,"grid limits");
 grid.push({n,triangles:tr.length,oldPoints:old,newPoints:m.unique,savingsPct:100*(1-m.unique/old),oldBytes,newBytes,jsMs:Date.now()-t0});
}
const pass4={grid,scope:"synthetic coplanar grids, not scene or GPU timing"};
// Packing boundaries and fallback identity throughout every fade phase.
let packing=0;for(const owner of [0,1,3999999,4194303])for(let w=0;w<=8;w++){const v=(owner|(w<<22))>>>0;assert((v&0x003fffff)===owner&&(v>>>22)===w,"packed state");packing++}
const pass5={packing,slotMax:12000000,workMax:4096,byteMax:12000000*20,shaderRegister:35};
return {pass1,pass2,pass3,pass4,pass5};
}
console.log(JSON.stringify(preflight(),null,2));
