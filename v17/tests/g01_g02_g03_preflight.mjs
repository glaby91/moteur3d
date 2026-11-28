// G01–G03 B preflight models; no native compilation.
import assert from 'node:assert/strict';
let seed=0x46ad7a91;
const r=()=>((seed=(Math.imul(seed,1664525)+1013904223)>>>0)/4294967296);
const N=20000, dot=(a,b)=>a.reduce((s,v,i)=>s+v*b[i],0), norm=a=>{const l=Math.hypot(...a);return a.map(x=>x/l);};
const cross=(a,b)=>[a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]];
// 1. Packed ABI: 36-byte vertices, 16-byte output, signed UNORM10 normals.
const buf=new DataView(new ArrayBuffer(N*36));let maxError=0;
for(let i=0;i<N;i++){const n=norm([r()-.5,r()-.5,r()-.5]),q=n.map(x=>Math.round((x*.5+.5)*1023)),pack=(q[0]|q[1]<<10|q[2]<<20)>>>0;const a=i*36;buf.setFloat32(a,i+.25,true);buf.setUint32(a+12,pack,true);buf.setUint32(a+28,i/3|0,true);buf.setUint32(a+32,i,true);const p=buf.getUint32(a+12,true),d=norm([p&1023,p>>>10&1023,p>>>20&1023].map(x=>x*2/1023-1));maxError=Math.max(maxError,Math.hypot(...n.map((x,j)=>x-d[j])));assert.equal(p>>>30,0);assert.equal(buf.getFloat32(a,true),i+.25);assert.equal(buf.getUint32(a+32,true),i);}
assert(maxError<.002);console.log('PASS 1',N,'packed records, normal max error',maxError);
// 2. One sample, safe average, canceled normals fall back to geometric normal.
let rays=0;for(let i=0;i<N;i++){const a=[r(),r(),0],b=[r(),r(),0],c=[r(),r(),0];const center=a.map((x,k)=>(x+b[k]+c[k])/3);assert(center.every(Number.isFinite));const n0=norm([r()-.5,r()-.5,r()-.5]),n1=norm([r()-.5,r()-.5,r()-.5]),n2=norm([r()-.5,r()-.5,r()-.5]);const sum=n0.map((x,k)=>x+n1[k]+n2[k]);const n=dot(sum,sum)>1e-12?norm(sum):[0,0,1];assert(Math.abs(dot(n,n)-1)<1e-12);rays++;}
assert.equal(rays,N);const zero=[0,0,0];assert.equal(dot(zero,zero),0);console.log('PASS 2',N,'single-center models');
// 3. Cache dependencies: solar-only or probe layer changes cannot invalidate direct lighting.
const direct=p=>JSON.stringify([p.counts,p.lights,p.colors,p.layout,p.mask]);const full=p=>JSON.stringify(p);
for(let i=0;i<N;i++){const p={counts:[3,8,1,1],lights:[r(),1,2,3],colors:[1,1,1,r()],layout:[0,0],mask:[0],sun:[r(),r()],layer:[1]};const sun={...p,sun:[r(),r()]};assert.equal(direct(p),direct(sun));assert.notEqual(full(p),full(sun));const intensity={...p,colors:[1,1,1,p.colors[3]+1]};assert.notEqual(direct(p),direct(intensity));const moved={...p,lights:[p.lights[0]+1,1,2,3]};assert.notEqual(direct(p),direct(moved));const layer={...p,layer:[2]};assert.equal(direct(p),direct(layer));assert.notEqual(full(p),full(layer));}
console.log('PASS 3',N,'cache dependency models');
// 4. Robust normal transform over extreme scales; normalize before float conversion.
for(let i=0;i<N;i++){const n=norm([r()-.5,r()-.5,r()-.5]),s=[0,1,2].map(()=>Math.fround(10**(-30+60*r()))),t=norm(cross(n,Math.abs(n[1])<.9?[0,1,0]:[1,0,0]));const Nw=norm(n.map((v,k)=>v/s[k])),Tw=norm(t.map((v,k)=>v*s[k]));assert(Nw.every(Number.isFinite));assert(Math.abs(dot(Nw,Tw))<1e-12);}
console.log('PASS 4',N,'extreme-scale normal models');
// 5. Stable transparent group order; no geometry changes, no omitted triangles.
const groups=Array.from({length:120},(_,i)=>({i,p:[r()*10,r()*10,r()*10],members:[i*2,i*2+1]}));const sort=f=>[...groups].sort((a,b)=>dot(b.p,f)-dot(a.p,f)||a.i-b.i).flatMap(g=>g.members);
for(let i=0;i<1000;i++){let f=norm([r()-.5,r()-.5,r()-.5]),a=sort(f);sort([0,0,1]);assert.deepEqual(sort(f),a);assert.equal(new Set(a).size,240);}
console.log('PASS 5 1000 group order models; crossing/offset planes remain an approximation');
