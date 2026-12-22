// Standalone: node v17/research/zdepth_dynamic_002.js
function run() {
  // Synthetic camera-space study: rigid transforms and bounded local deformation.
  let seed=251216;const rand=()=>{seed=(Math.imul(seed,1664525)+1013904223)>>>0;return seed/4294967296};
  const u=(a,b)=>a+(b-a)*rand(),dot=(a,b)=>a[0]*b[0]+a[1]*b[1]+a[2]*b[2],add=(a,b)=>a.map((v,i)=>v+b[i]),sub=(a,b)=>a.map((v,i)=>v-b[i]),mul=(a,k)=>a.map(v=>v*k),cross=(a,b)=>[a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]],unit=a=>mul(a,1/Math.sqrt(dot(a,a)));
  const axes=a=>[[Math.cos(a),0,Math.sin(a)],[0,1,0],[-Math.sin(a),0,Math.cos(a)]];
  const transform=(c,r,p)=>add(c,add(mul(r[0],p[0]),add(mul(r[1],p[1]),mul(r[2],p[2]))));
  const corners=(e)=>[-1,1].flatMap(x=>[-1,1].flatMap(y=>[-1,1].map(z=>[x*e[0],y*e[1],z*e[2]])));
  const margin=1e-7;
  function wall(c,yaw,w,h){
    const r=axes(yaw),p=[[-w,-h,0],[w,-h,0],[w,h,0],[-w,h,0]].map(v=>transform(c,r,v));
    if(p.some(v=>v[2]<=.08))return null;
    const planes=p.map((v,i)=>{let n=unit(cross(v,p[(i+1)%4]));return dot(n,c)>0?n:mul(n,-1)});
    let n=r[2];if(dot(n,c)<0)n=mul(n,-1);
    return {c,r,w,h,planes,n,d:dot(n,c)};
  }
  function minSupport(n,c,r,e){return dot(n,c)-e.reduce((s,v,i)=>s+v*Math.abs(dot(n,r[i])),0)}
  function test(w,c,r,e){return minSupport([0,0,1],c,r,e)>.08+margin && w.planes.every(n=>minSupport(n,c,r,e)>margin)&&minSupport(w.n,c,r,e)>w.d+margin}
  function cornerTest(w,pts){return pts.every(p=>p[2]>.08+margin&&w.planes.every(n=>dot(n,p)>margin)&&dot(w.n,p)>w.d+margin)}
  function witness(w,p){const denom=dot(w.n,p);if(!(denom>0))return false;const t=w.d/denom;if(!(t>0&&t<1))return false;const q=sub(mul(p,t),w.c);return Math.abs(dot(q,w.r[0]))<w.w && Math.abs(dot(q,w.r[1]))<w.h}
  const out={scenes:1000,objects:0,tests:0,cornerMismatches:0,sampledFailures:0,static:{n:0,obb:0,aabb:0},rigid:{n:0,obb:0,aabb:0},deformed:{n:0,obb:0,aabb:0},unknown:{n:0,culled:0},unsafeUndeformedWitnesses:0,unsafeStaleWitnesses:0,sampledPoints:0};
  const identity=axes(0);
  for(let scene=0;scene<1000;scene++){
    const walls=Array.from({length:3},()=>wall([u(-4,4),u(-2,2),u(3,14)],u(-.8,.8),u(1,6),u(1,4))).filter(Boolean);
    for(let i=0;i<80;i++){
      const type=["static","rigid","deformed","unknown"][i%4],c=[u(-12,12),u(-7,7),u(.01,35)],r=axes(type==="static"?0:u(-Math.PI,Math.PI)),e=[u(.1,2),u(.1,2),u(.1,2)],amp=type==="deformed"?u(.05,2):0,phase=u(0,6.28),freq=u(.4,4);
      out.objects++;out[type].n++;
      if(type==="unknown")continue; // no certified bound: always visible
      const envelope=[e[0]+amp,e[1],e[2]],box=corners(envelope).map(p=>transform(c,r,p)),worldExtent=[0,1,2].map(j=>envelope.reduce((s,v,k)=>s+v*Math.abs(r[k][j]),0));
      let hit=false,hitA=false,unsafe=false,stale=false;
      const actual=[];
      for(const x of [-1,0,1])for(const y of [-1,0,1])for(const z of [-1,0,1])actual.push(transform(c,r,[x*e[0]+amp*Math.sin(phase+y*e[1]*freq),y*e[1],z*e[2]]));
      const prev=add(c,[u(-4,4),0,u(-2,2)]);
      for(const w of walls){
        const h=test(w,c,r,envelope);out.tests++;
        if(h!==cornerTest(w,box))out.cornerMismatches++;
        hitA||=test(w,c,identity,worldExtent);
        if(h){hit=true;out.sampledPoints+=actual.length;if(!actual.every(p=>witness(w,p)))out.sampledFailures++;}
        if(type==="deformed"&&test(w,c,r,e)&&!actual.every(p=>witness(w,p)))unsafe=true;
        if(type==="rigid"&&test(w,prev,r,e)&&!actual.every(p=>witness(w,p)))stale=true;
      }
      out[type].obb+=Number(hit);out[type].aabb+=Number(hitA);
      out.unsafeUndeformedWitnesses+=Number(unsafe);out.unsafeStaleWitnesses+=Number(stale);
    }
  }
  if(out.cornerMismatches||out.sampledFailures||out.unknown.culled)throw Error(JSON.stringify(out));
  return out;
}
console.log(JSON.stringify(run(), null, 2));
