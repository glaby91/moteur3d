// LT2.010 A2 hostile independent model. Node >= 18. Not native C++/GPU.
"use strict";
const counts=Array(10).fill(0),bad=[];
function ck(p,ok,msg){counts[p-1]++;if(!ok)throw Error("pass "+p+": "+msg);}
let seed=0x2010a2;
const rnd=()=>{seed=(Math.imul(seed,1664525)+1013904223)>>>0;return seed/4294967296;};
const f=Math.fround,clamp=(x,l,h)=>Math.max(l,Math.min(h,x));
const dot=(a,b)=>a.reduce((s,x,i)=>s+x*b[i],0),norm=a=>Math.sqrt(dot(a,a));
const fin=a=>a.every(Number.isFinite);
function viewOK(v){return fin(v.eye)&&v.eye.every(x=>Math.abs(x)<=1e6)&&[v.f,v.r,v.u].every(a=>fin(a)&&Math.abs(dot(a,a)-1)<.01)&&Math.abs(dot(v.f,v.r))<.01&&Math.abs(dot(v.f,v.u))<.01&&Math.abs(dot(v.r,v.u))<.01&&[v.tan,v.aspect].every(x=>Number.isFinite(x)&&x>.001&&x<100)&&Number.isFinite(v.sun)&&Math.abs(v.sun)<=1.001&&Number.isInteger(v.w)&&Number.isInteger(v.h)&&v.w>0&&v.h>0&&v.w<=16384&&v.h<=16384;}
const base={eye:[0,0,0],f:[0,0,1],r:[1,0,0],u:[0,1,0],tan:1,aspect:16/9,sun:0,w:1920,h:1080};
const ordinary=s=>s<-.06?0:s<.18?1:2;
function band(s,p){return p>2?ordinary(s):p===0?(s>=.20?2:s>=-.04?1:0):p===2?(s<-.08?0:s<.16?1:2):s<-.08?0:s>=.20?2:1;}
function budget(n,b){n=clamp(n,64,4096);return Math.max(64,b===2?Math.floor(n/2):b===1?Math.floor(n*3/4):n);}
function project(c,r,v){
 const d=c.map((x,i)=>x-v.eye[i]),z=dot(d,v.f),x=dot(d,v.r),y=dot(d,v.u);
 if(!fin([x,y,z,r])||r<0)return {px:-1};
 const eps=1e-9*(1+Math.abs(x)+Math.abs(y)+Math.abs(z)+r),rx=r*norm(v.r)+eps,ry=r*norm(v.u)+eps,rz=r*norm(v.f)+eps,lo=z-rz,hi=z+rz,sx=v.tan*v.aspect,sy=v.tan;
 if(hi<.08||Math.abs(x)-rx>sx*hi||Math.abs(y)-ry>sy*hi)return {px:0};
 if(lo<=.08)return {px:v.w*v.h,rect:[-1,1,-1,1]};
 const range=(p,pr,s)=>[Math.max(-1,(p-pr)/(p-pr<0?lo:hi)/s),Math.min(1,(p+pr)/(p+pr>0?lo:hi)/s)];
 const a=range(x,rx,sx),b=range(y,ry,sy);
 return {px:Math.min(v.w*v.h,Math.max(0,a[1]-a[0])*Math.max(0,b[1]-b[0])*.25*v.w*v.h),rect:[...a,...b]};
}
// 1. Malformed camera / numbers.
ck(1,viewOK(base),"valid");
for(const x of [NaN,Infinity,-Infinity,0,-1,1e30])for(const key of ["tan","aspect","w","h"])ck(1,!viewOK({...base,[key]:x}),key);
for(const x of [NaN,Infinity,-Infinity,1e30])for(const key of ["eye","f","r","u"])ck(1,!viewOK({...base,[key]:[x,0,0]}),key);
for(const x of [NaN,Infinity,-Infinity,2,-2])ck(1,!viewOK({...base,sun:x}),"sun");
ck(1,!viewOK({...base,r:[0,0,1]}),"parallel basis");
// 2. Projection property: sample points inside sphere with perturbed legal basis.
let visible=0;
for(let i=0;i<50000;i++){
 const v={...base,tan:f(.0011+rnd()*8),aspect:f(.05+rnd()*5),f:[0,0,f(.997+rnd()*.006)],r:[f(.997+rnd()*.006),0,0],u:[0,f(.997+rnd()*.006),0],eye:[f((rnd()-.5)*2e6),f((rnd()-.5)*2e6),f((rnd()-.5)*2e6)]};
 const r=f(rnd()*200),c=v.eye.map((x,k)=>f(x+(rnd()-.5)*(k===2?600:500)));
 const a=project(c,r,v);
 ck(2,a.px>=0&&a.px<=v.w*v.h,"area");
 for(let j=0;j<5;j++){
  const dir=[rnd()-.5,rnd()-.5,rnd()-.5],len=norm(dir)||1,sc=r*Math.cbrt(rnd())/len;
  const d=c.map((x,k)=>x+dir[k]*sc-v.eye[k]),z=dot(d,v.f);
  if(z<.08)continue;
  const x=dot(d,v.r)/z/(v.tan*v.aspect),y=dot(d,v.u)/z/v.tan;
  if(Math.abs(x)<=1&&Math.abs(y)<=1){visible++;ck(2,a.px>0&&x>=a.rect[0]-1e-8&&x<=a.rect[1]+1e-8&&y>=a.rect[2]-1e-8&&y<=a.rect[3]+1e-8,"visible point lost");}
 }
}
ck(2,visible>1000,"coverage");
// 3. Near plane, extremes, tangencies, corrupted radii.
for(const [c,r,want] of [[[0,0,-10],1,0],[[1e5,0,.05],1,0],[[0,0,.05],1,base.w*base.h],[[0,0,1],-1,-1],[[0,0,1],NaN,-1],[[1e6,1e6,1e6],1e6,base.w*base.h]])ck(3,project(c,r,base).px===want,"near/extreme");
for(let i=0;i<20000;i++){const c=[f((rnd()-.5)*2e6),f((rnd()-.5)*2e6),f((rnd()-.5)*2e6)],r=f(rnd()*3.5e6),a=project(c,r,{...base,w:16384,h:16384});ck(3,Number.isFinite(a.px)&&a.px>=0&&a.px<=268435456,"extreme");}
// 4. Uint32 budgets and multiplication.
for(const n of [0,1,63,64,65,511,512,4095,4096,4097,0x7fffffff,0xffffffff])for(const b of [0,1,2,3])ck(4,budget(n,b)>=64&&budget(n,b)<=4096,"uint32 budget");
for(let i=0;i<50000;i++){let n=Math.floor(rnd()*2**32);ck(4,budget(n,2)<=budget(n,1)&&budget(n,1)<=budget(n,0)&&budget(n,0)<=4096,"monotonic");}
// 5. Hysteresis; former thresholds flip on every frame.
let b=0,oldFlips=0,newFlips=0,prevOld=0;
for(let i=0;i<20000;i++){const s=i%2?-.059:-.061;const nb=band(s,b),ob=ordinary(s);newFlips+=nb!==b;oldFlips+=ob!==prevOld;b=nb;prevOld=ob;ck(5,b===0,"night hysteresis");}
ck(5,band(.21,0)===2&&band(-.09,2)===0&&band(.17,2)===2&&band(.15,2)===1,"jumps");
// 6. Camera rotation plus sub-threshold translation, legacy counterexample.
let oldEye=0,newEye=0,oldLOD=0,newLOD=0;
for(let i=1;i<=1000;i++){const x=i*.04;if(x-oldEye>=.25)oldLOD++;oldEye=x;if(x-newEye>=.25){newEye=x;newLOD++;}ck(6,x-newEye<.25+1e-9,"accumulation");}
ck(6,oldLOD===0&&newLOD>100,"reproduced lost movement");
// 7. Actual partition style (unstable) and rank then distance buckets.
function partition(a,l,h,p){let i=l,j=h-1;while(i<=j){while(i<=j&&p(a[i]))i++;while(i<=j&&!p(a[j]))j--;if(i<j){[a[i],a[j]]=[a[j],a[i]];i++;j--;}}return i;}
const db=d=>d<400?0:d<2500?1:d<10000?2:3;
function distances(a,l,h){let m=partition(a,l,h,x=>x.d<2500);partition(a,l,m,x=>x.d<400);partition(a,m,h,x=>x.d<10000);}
function sortJobs(a){let l=0;for(let rank=5;rank>1;rank--){let h=partition(a,l,a.length,x=>x.r>=rank);distances(a,l,h);l=h;}distances(a,l,a.length);}
let oldOrderFailures=0;
for(let i=0;i<2000;i++){let a=Array.from({length:128},(_,id)=>({id,r:1+Math.floor(rnd()*5),d:rnd()*20000})),o=a.slice();distances(o,0,o.length);let h=o.length;for(let rank=1;rank<5;rank++)h=partition(o,0,h,x=>x.r>rank);
 if(o.some((x,k)=>k&&x.r===o[k-1].r&&db(x.d)<db(o[k-1].d)))oldOrderFailures++;
 sortJobs(a);ck(7,new Set(a.map(x=>x.id)).size===128,"permutation");ck(7,a.every((x,k)=>!k||x.r<a[k-1].r||(x.r===a[k-1].r&&db(x.d)>=db(a[k-1].d))),"rank order");}
ck(7,oldOrderFailures>0,"legacy instability");
// 8. Passive receiver promotion only when donor requested.
for(let i=0;i<10000;i++){const d=new Uint8Array(64),jobs=[];for(let k=0;k<30;k++){let s=Math.floor(rnd()*64),r=1+Math.floor(rnd()*5);if(!d[s])jobs.push(s);d[s]=Math.max(d[s],r);}const before=d.slice(),jobCount=jobs.length;
 for(let k=0;k<60;k++){let s=Math.floor(rnd()*66),r=1+Math.floor(rnd()*5);if(s<d.length&&d[s])d[s]=Math.max(d[s],r);}
 ck(8,jobs.length===jobCount&&d.every((x,k)=>!!x===!!before[k]&&x>=before[k]),"passive creates work");}
// 9. Stateful cache, fade, random view/mask/epoch churn, then convergence.
const N=1024;let valid=new Uint8Array(N),weight=new Uint8Array(N),desired=new Uint8Array(N),epoch=0,cached=0;
for(let frame=0;frame<4000;frame++){
 const change=frame<3900&&rnd()<.1;if(change){epoch++;valid.fill(0);weight.fill(0);cached=0;}
 if(frame<3900&&(change||rnd()<.35))for(let s=0;s<N;s++)desired[s]=rnd()<.4?1+Math.floor(rnd()*5):0;
 if(frame===3900)desired.fill(5);
 const jobs=[];for(let s=0;s<N;s++)if(desired[s]&&!valid[s])jobs.push(s);
 jobs.sort((a,b)=>desired[b]-desired[a]);let n=change?0:budget(512,frame%3);
 for(const s of jobs.slice(0,n)){ck(9,!valid[s]&&desired[s]>0,"duplicate job");valid[s]=1;cached++;}
 for(let s=0;s<N;s++){let g=valid[s]&&desired[s]?8:0;if(weight[s]<g)weight[s]++;else if(weight[s]>g)weight[s]--;ck(9,weight[s]<=8&&(!weight[s]||valid[s]),"invalid fade");}
 ck(9,cached===valid.reduce((a,x)=>a+x,0)&&cached<=N,"cached counter");
}
ck(9,cached===N&&weight.every(x=>x===8),"eventual convergence");
// 10. Integer byte arithmetic with BigInt; conservative Candidate size model 40..64.
const M=1024n*1024n,T=4000000n,S=T*3n,U=0xffffffffn;
ck(10,((T-1n)<<2n)+2n<=U&&T<=1n<<22n&&S*16n<=U&&S*4n<=U&&4096n*8n<=U,"native field bounds");
let rejected=0;
for(let i=0;i<30000;i++){const t=BigInt(Math.floor(rnd()*4000001)),c=BigInt(Math.floor(rnd()*Number(t+1n))),s=BigInt(Math.floor(rnd()*Number(c*3n+1n))),cs=40n+BigInt(Math.floor(rnd()*25)),nodes=BigInt(Math.floor(rnd()*268435457)),cap=BigInt(Math.floor(rnd()*134217729));
 const cpu=t*4n+c*(cs+16n+4n)+s*27n+nodes+4096n*8n+2n*M,gpu=t*4n+c*16n+s*20n+4096n*8n;
 const ok=cpu<=256n*M&&gpu<=cap&&s>0n&&s*16n<=128n*M&&c*16n<=128n*M&&t*4n<=128n*M&&s*4n<=128n*M;
 if(!ok)rejected++;else ck(10,cpu<=256n*M&&gpu<=128n*M&&s*16n<=U&&s*4n<=U,"accepted overflow");
 ck(10,cpu>=0n&&gpu>=0n&&s<=c*3n,"integer bounds");
}
ck(10,rejected>0,"stress rejection");
const result={checks:counts.reduce((a,b)=>a+b,0),passes:counts,visibleSpherePoints:visible,oldSkyFlips:oldFlips,newSkyFlips:newFlips,oldLOD,newLOD,oldOrderFailures,memoryRejected:rejected,scope:"independent JS model, not C++ or GPU"};
console.log(JSON.stringify(result,null,2));
