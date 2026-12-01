// Independent overflow models, no native build.
function overflowTest(){
 const assert=(x,m)=>{if(!x)throw Error(m)},U32=0xffffffff,MAX=4000000,mask=0x03ffffff,capacity=60;
 let seed=0x8e17abcd;const rand=()=>((seed=(Math.imul(seed,1664525)+1013904223)>>>0)/4294967296);
 const validRange=(first,count,n,prior)=>Number.isInteger(first)&&Number.isInteger(count)&&first>=0&&count>=0&&first<=n&&count===n-first&&prior<=first;
 const validateRemap=(ids,n)=>{if(n<0||n>MAX)return false;let expected=0;for(const id of ids){if(id===U32)continue;if(id>=n||id!==expected++)return false;}return expected===n;};
 const pop=x=>(x&1)+((x>>>1)&1)+((x>>>2)&1);
 let descriptorCases=0,rangeCases=0,workCases=0,remapCases=0;
 for(let i=0;i<100000;i++){
   const stored=1+Math.floor(rand()*7),active=Math.floor(rand()*8)&stored,count=pop(stored);
   const off=i%3===0?mask+1-count:Math.floor(rand()*(mask+2-count));
   const desc=(off|(stored<<26)|(active<<29))>>>0;
   assert((desc&mask)===off&&((desc>>>26)&7)===stored&&(desc>>>29)===active,"descriptor limit");
   for(let k=0;k<3;k++)if(stored&(1<<k)){const slot=off+pop(stored&((1<<k)-1));assert(slot>=off&&slot<=mask,"slot range");}
   const tri=i%2===0?MAX-1:Math.floor(rand()*MAX),corner=i%3,token=((tri<<2)|corner)>>>0;
   assert((token>>>2)===tri&&(token&3)===corner,"token");
   const byte=(tri*3+corner)*36+35;assert(byte<U32&&byte<MAX*3*36,"raw byte bound");
   descriptorCases++;
 }
 for(const first of [-2147483648,-1,0,1,MAX-1,MAX,2147483647])for(const count of [-2147483648,-1,0,1,MAX-1,MAX,2147483647])for(const n of [0,1,MAX])for(const prior of [0,1,MAX]){
   const v=validRange(first,count,n,prior),ref=first>=0&&count>=0&&first+count===n&&prior<=first;
   assert(v===ref,"signed range");rangeCases++;
 }
 for(let i=0;i<10000;i++){
   const n=1+Math.floor(rand()*32),ids=[];for(let j=0;j<n;j++){if(rand()<.4)ids.push(U32);ids.push(j);}
   assert(validateRemap(ids,n),"valid remap");
   const at=ids.findIndex(x=>x!==U32);let bad=ids.slice();bad[at]=n;assert(!validateRemap(bad,n),"invalid id");
   bad=ids.slice();bad[at]=U32;assert(!validateRemap(bad,n),"missing");
   if(n>1){bad=ids.slice();bad[bad.lastIndexOf(n-1)]=0;assert(!validateRemap(bad,n),"duplicate");}
   remapCases+=n>1?4:3;
 }
 for(const request of [0,1,63,64,65,511,512,513,4095,4096,4097,U32])for(const used of [0,1,63,64,511,512,4095,4096,4097]){
   const limit=Math.max(64,Math.min(4096,request)),accepted=used<=limit;
   if(accepted)assert(used*8<=32768&&Math.ceil(used/64)<=64,"work range");
   workCases++;
 }
 assert(MAX*3<=mask+1&&MAX*3*16<=U32&&MAX<=65535*64&&MAX<=512*32*256,"capacity proof");
 // Model exact shader LIFO child order, including malformed graph rejection.
 function traversal(nodes,orderCount,order,triangleCount){
   if(!nodes.length||order.length!==orderCount)return {ok:false,peak:0};
   if(order.some(x=>x!==U32&&x>=triangleCount))return {ok:false,peak:0};
   const stack=[0],seen=new Set();let peak=1;
   while(stack.length){const id=stack.pop();if(id>=nodes.length||id<0||seen.has(id))return {ok:false,peak};seen.add(id);
    const n=nodes[id];
    if(n.count){if(n.children.length||n.first+n.count>order.length)return {ok:false,peak};}
    else {if(n.children.length<2||n.children.length>4||n.children.length>capacity-stack.length)return {ok:false,peak,required:stack.length+n.children.length};stack.push(...n.children);peak=Math.max(peak,stack.length);}
   }
   return {ok:seen.size===nodes.length,peak};
 }
 function comb(depth,fan){const nodes=[{children:[],count:1,first:0}];let id=0;for(let d=0;d<depth;d++){let children=[];for(let k=0;k<fan;k++){children.push(nodes.length);nodes.push({children:[],count:1,first:0});}nodes[id]={children,count:0,first:0};id=children[fan-1];}return nodes;}
 let bvhCases=0;const boundaries=[];
 for(let fan=2;fan<=4;fan++)for(let depth=0;depth<100;depth++){const result=traversal(comb(depth,fan),1,[0],1),required=1+depth*(fan-1);assert(result.ok===(required<=capacity),"stack bound");if(result.ok)assert(result.peak===required,"peak");if(required>=57&&required<=64)boundaries.push({fan,depth,required,accepted:result.ok});bvhCases++;}
 const malformed=[
  [{children:[0,1],count:0,first:0},{children:[],count:1,first:0}],
  [{children:[1,1],count:0,first:0},{children:[],count:1,first:0}],
  [{children:[1,3],count:0,first:0},{children:[],count:1,first:0}],
  [{children:[],count:2,first:0}],
  [{children:[],count:1,first:0},{children:[],count:1,first:0}],
  [{children:[1],count:1,first:0},{children:[],count:1,first:0}]
 ];
 for(const nodes of malformed){assert(!traversal(nodes,1,[0],1).ok,"malformed bvh");bvhCases++;}
 assert(!traversal(comb(0,2),1,[1],1).ok,"bad order id");bvhCases++;
 // Vary finite and nonfinite projection results; fallback avoids propagating NaN.
 let numericCases=0;
 for(let i=0;i<20000;i++){let a=i%5===0?Infinity:i%5===1?NaN:(rand()-.5)*1e30,b=(rand()-.5)*1e30;let raw=[1-a-b,a,b];let out=raw.every(Number.isFinite)?raw.map(x=>Math.max(0,Math.min(1,x))):null;if(out){let sum=out.reduce((x,y)=>x+y,0);out=out.map(x=>x/Math.max(1e-8,sum));assert(out.every(Number.isFinite),"finite bary");}else assert(raw.some(x=>!Number.isFinite(x)),"fallback");numericCases++;}
 return {descriptorCases,rangeCases,remapCases,workCases,bvhCases,numericCases,boundaries,limits:{triangles:MAX,maxVertexBytes:MAX*3*36,maxExtraSlots:MAX*3,maxExtraRadianceBytes:MAX*3*16,maxDispatchGroups:Math.ceil(MAX/64),adaptiveMaskCapacity:512*32*256,descriptorCapacity:mask+1,workBytes:4096*8},scope:"independent JavaScript boundary models; not C++/HLSL compilation or real scene BVH traversal"};
}
console.log(JSON.stringify(overflowTest(),null,2));
