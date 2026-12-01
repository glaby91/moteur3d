// Independent numerical model, not native GPU execution.
const assert=(x,m)=>{if(!x)throw Error(m)};
const band=s=>s<-.06?0:s<.18?1:2;
const budget=(l,s)=>Math.max(64,band(s)===2?Math.floor(l/2):band(s)===1?Math.floor(l*3/4):l);
const priority=(px,s,h)=>px<0?5:px===0?1:Math.min(5,(px<64?2:px<512?3:px<4096?4:5)+(band(s)<2&&h>.15?1:0));
function pixels(x,y,z,r,w,h,tan=1,aspect=w/h){
 if(![x,y,z,r].every(Number.isFinite)||r<0)return -1;
 if(z+r<.08)return 0;
 if(z-r<=.08)return w*h;
 let nx=x/z/(tan*aspect),ny=y/z/tan,rx=r*(1+Math.abs(x/z))/(z-r)/(tan*aspect),ry=r*(1+Math.abs(y/z))/(z-r)/tan;
 return Math.max(0,Math.min(1,nx+rx)-Math.max(-1,nx-rx))*Math.max(0,Math.min(1,ny+ry)-Math.max(-1,ny-ry))*.25*w*h;
}
let count=0,seed=2010;const rnd=()=>{seed=(Math.imul(seed,1664525)+1013904223)>>>0;return seed/4294967296};
for(let i=0;i<30000;i++){
 const w=1+Math.floor(rnd()*16384),h=1+Math.floor(rnd()*16384),x=(rnd()-.5)*1000,y=(rnd()-.5)*1000,z=(rnd()-.5)*1000,r=rnd()*100;
 const px=pixels(x,y,z,r,w,h);assert(px>=0&&px<=w*h+1e-6,"projection bounds");
 const day=priority(px,.3,.7),night=priority(px,-.3,.7);
 assert(day>=1&&night<=5&&night>=day,"night ranking");
 const l=64+Math.floor(rnd()*4033);assert(budget(l,.3)>=64&&budget(l,.3)<=budget(l,0)&&budget(l,0)<=budget(l,-.3)&&budget(l,-.3)<=l,"budget bounds");
 count+=3;
}
for(const s of [-.3,0,.3])for(const px of [-1,0,1,63,64,511,512,4095,4096,1e8]){assert(priority(px,s,.3)>=1&&priority(px,s,.3)<=5,"rank bounds");count++;}
for(let i=0;i<1000;i++){const n=256,desired=new Uint8Array(n),jobs=[];for(let k=0;k<1000;k++){let slot=Math.floor(rnd()*n),rank=1+Math.floor(rnd()*5);if(!desired[slot])jobs.push(slot);desired[slot]=Math.max(desired[slot],rank);}assert(new Set(jobs).size===jobs.length,"duplicate alias");jobs.sort((a,b)=>desired[b]-desired[a]);assert(jobs.every((s,k)=>k===0||desired[jobs[k-1]]>=desired[s]),"priority order");assert(jobs.length===desired.reduce((a,b)=>a+(b>0),0),"work preserved");count+=3;}
assert(pixels(0,0,-10,1,1920,1080)===0,"behind");assert(pixels(0,0,.05,1,1920,1080)===1920*1080,"near");assert(pixels(100,0,10,1,1920,1080)===0,"offscreen");count+=3;
const result={checks:count,scope:"independent JS model only",budget512:{day:budget(512,.3),twilight:budget(512,0),night:budget(512,-.3)}};console.log(JSON.stringify(result));
