// G01-G03 mathematical preflight; no C++/HLSL compilation.
import assert from 'node:assert/strict';
let seed=0x6a09e667;
function rng(){seed=(Math.imul(seed,1664525)+1013904223)>>>0;return seed/4294967296;}
const dot=(a,b)=>a.reduce((s,v,i)=>s+v*b[i],0),sub=(a,b)=>a.map((v,i)=>v-b[i]),mul=(a,k)=>a.map(v=>v*k),len=a=>Math.hypot(...a);
const unit=a=>mul(a,1/len(a)),cross=(a,b)=>[a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]];
// 1: 36-byte raw stream, packed signed normals, corner in unused alpha bits.
const n=10000,bytes=new ArrayBuffer(n*36),v=new DataView(bytes);
let maxNormalError=0;
for(let i=0;i<n;i++){
 const a=i*36,normal=unit([rng()-.5,rng()-.5,rng()-.5]),corner=i%3;
 const q=normal.map(x=>Math.round((x*.5+.5)*1023));
 const packed=(q[0]|q[1]<<10|q[2]<<20|corner<<30)>>>0;
 v.setFloat32(a,i+.25,true);v.setUint32(a+12,packed,true);v.setUint32(a+24,i%256,true);v.setUint32(a+28,Math.floor(i/3),true);v.setUint32(a+32,123+i,true);
 const r=v.getUint32(a+12,true);assert.equal(r>>>30,corner);const decoded=unit([r&1023,(r>>>10)&1023,(r>>>20)&1023].map(x=>2*x/1023-1));
 maxNormalError=Math.max(maxNormalError,len(sub(normal,decoded)));
 assert.equal(v.getFloat32(a,true),i+.25);assert.equal(v.getUint32(a+28,true),Math.floor(i/3));assert.equal(v.getUint32(a+32,true),123+i);
}
assert(maxNormalError<.002);
console.log('PASS 1: 10000 packed records; max normal error',maxNormalError);
// 2: shared diagonal continuity, per-light masks and large triangle light support.
for(let i=0;i<n;i++){
 let t=rng(),left=rng()<.5?0:1,right=rng()<.5?0:1;
 let a=dot([1-t,0,t],[left,1,right]),b=dot([1-t,t,0],[left,right,0]);assert(Math.abs(a-b)<1e-12);
 const k=i%64,word=k>>>5,bit=(1<<(k&31))>>>0,m=[0,0];m[word]=bit;assert((m[word]&bit)!==0);assert.equal(m[1-word],0);
}
const radius=.5,light=[0,0,.2],vertices=[[-2,-2,0],[2,-2,0],[0,2,0]];
assert(vertices.every(p=>len(sub(p,light))>radius));assert(len(sub([0,0,0],light))<radius);
console.log('PASS 2: 10000 diagonal/mask cases, interior light with all corners outside radius');
// 3: relative tangent validity under zoom and reflected UV signs.
for(let i=0;i<n;i++){
 let scale=10**(-6+12*rng()),sgn=rng()<.5?-1:1,dx=[scale,0],dy=[0,sgn*scale],det=dx[0]*dy[1]-dx[1]*dy[0];
 assert(det*det>1e-10*dot(dx,dx)*dot(dy,dy));assert.equal(Math.sign(det),sgn);
 let tangent=[1,0,0],normal=[0,0,1],rawB=[0,sgn,0],bitangent=mul(cross(normal,tangent),dot(cross(normal,tangent),rawB)<0?-1:1);assert.equal(bitangent[1],sgn);
}
console.log('PASS 3: 10000 scale/UV orientation cases');
// 4: inverse transpose preserves normal perpendicularity after nonuniform scaling.
for(let i=0;i<n;i++){
 let nrm=unit([rng()-.5,rng()-.5,rng()-.5]),t=unit(cross(nrm,Math.abs(nrm[1])<.9?[0,1,0]:[1,0,0])),s=[.1+9*rng(),.1+9*rng(),.1+9*rng()];
 let N=unit(nrm.map((x,j)=>x/s[j])),T=t.map((x,j)=>x*s[j]);assert(Math.abs(dot(N,T))<1e-12);
}
console.log('PASS 4: 10000 inverse-transpose checks');
// 5: group order total, deterministic, no triangle omitted, same pose after camera turns.
const groups=Array.from({length:300},(_,i)=>({id:i,center:[rng()*10,rng()*10,rng()*10],members:[2*i,2*i+1]}));
const order=f=>[...groups].sort((a,b)=>dot(b.center,f)-dot(a.center,f)||a.id-b.id).flatMap(g=>g.members);
for(let i=0;i<1000;i++){
 let f=unit([rng()-.5,rng()-.5,rng()-.5]),a=order(f);order([0,1,0]);assert.deepEqual(order(f),a);
 assert.equal(new Set(a).size,600);for(let j=0;j<a.length;j+=2)assert.equal(a[j+1],a[j]+1);
}
console.log('PASS 5: 1000 deterministic group order and coverage checks');
