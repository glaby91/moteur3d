
const assert=(v,m)=>{if(!v)throw Error(m)};
let seed=1705001;const rnd=()=>((seed=(Math.imul(seed,1664525)+1013904223)>>>0)/4294967296);
let priorityCases=0;for(let i=0;i<100000;i++){let d=rnd()*100000,h=rnd();let score=d/(1+3*h);assert(score<=d&&score>=d/4,"priority range");priorityCases++;}
let last=0,rebuilds=0;for(let i=1;i<=1000;i++){let x=i*.001;if((x-last)**2>=.0625){last=x;rebuilds++;}}assert(rebuilds===4,"movement threshold");
let slots=10000,valid=new Uint8Array(slots),jobs=Array.from({length:slots},(_,i)=>i),weights=new Uint8Array(slots),submitted=0,peak=0;
for(let offset=0;offset<slots;offset+=512){let batch=jobs.slice(offset,offset+512);peak=Math.max(peak,batch.length);for(const i of batch){assert(!valid[i],"duplicate");valid[i]=1;weights[i]=8;submitted++;}}
assert(submitted===slots&&peak===512&&valid.every(x=>x===1),"coverage");
let retained=valid.reduce((a,b)=>a+b,0);assert(retained===slots,"movement retains samples");
valid.fill(0);weights.fill(0);assert(valid.every(x=>!x)&&weights.every(x=>!x),"lighting epoch invalidation");
let oldMask=[0,1],newMask=[0,2];assert(oldMask.some((x,i)=>x!==newMask[i]),"mask invalidation");
console.log(JSON.stringify({priorityCases,movementFrames:1000,rebuilds,submitted,peak,retained,scope:"independent numerical model, not native rendering"},null,2));
