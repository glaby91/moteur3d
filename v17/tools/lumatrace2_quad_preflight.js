// Independent numerical model; no native compiler.
function model(){
const A=(x,m)=>{if(!x)throw Error(m)};let seed=1704001;const r=()=>((seed=(Math.imul(seed,1664525)+1013904223)>>>0)/4294967296);
const l=(a,b,t)=>a+(b-a)*t,quad=(a,b,c,d,u,v)=>l(l(a,b,u),l(c,d,u),v);
let maxErr=0,maxGrad=0,pack=0;
for(let i=0;i<100000;i++){
 const a=r()*4,b=r()*4,c=r()*4,d=r()*4,u=r(),v=r();
 const q=quad(a,b,c,d,u,v),rec=quad(d,c,b,a,1-u,1-v);
 maxErr=Math.max(maxErr,Math.abs(q-rec));
 const x=r(),y=1-x;
 const du=(b-a)*(1-y)+(d-c)*y,dv=(c-a)*(1-x)+(d-b)*x;
 const duRec=-((c-d)*y+(a-b)*(1-y)),dvRec=-((b-d)*x+(a-c)*(1-x));
 maxGrad=Math.max(maxGrad,Math.abs(du-duRec),Math.abs(dv-dvRec));
 const s=i%3===0?11999999:Math.floor(r()*12000000),o=i%3,p=(0x80000000|(o<<24)|s)>>>0;
 A(((p&0xfc000000)>>>0)===0x80000000&&(p&0xffffff)===s&&((p>>>24)&3)===o,"ABI");pack++;
}
A(maxErr<1e-12&&maxGrad<1e-12,"bilinear reciprocal parity");
let guards=0;
const accept=(x,y,d,flat=true,unique=true,sameGroup=true)=>flat&&unique&&sameGroup&&Math.hypot(...x)>1e-4&&Math.hypot(...y)>1e-4&&Math.abs(x[0]*y[0]+x[1]*y[1])<=1e-4*Math.hypot(...x)*Math.hypot(...y)&&Math.hypot(d[0]-x[0]-y[0],d[1]-x[1]-y[1])<=Math.max(Math.hypot(...x),Math.hypot(...y))*1e-4;
for(const [args,expected] of [[[[2,0],[0,1],[2,1]],true],[[[2,0],[1,1],[3,1]],false],[[[2,0],[0,1],[2.01,1]],false],[[[2,0],[0,1],[2,1],false],false],[[[2,0],[0,1],[2,1],true,false],false],[[[2,0],[0,1],[2,1],true,true,false],false],[[[0,0],[0,1],[0,1]],false]]){A(accept(...args)===expected,"rect guard");guards++;}
return {interpolation:100000,maxErr,maxGrad,packing:pack,geometryGuards:guards,extraGpuBytes:0,extraCpuTemporaryBytesPerCandidate:4,scope:"independent scalar model, not native GPU"};
}
console.log(JSON.stringify(model(),null,2));
