function run(){
 const F=Math.fround;let seed=0x270500a;const rnd=()=>{seed^=seed<<13;seed^=seed>>>17;seed^=seed<<5;return seed>>>0};const unit=()=>rnd()/4294967296;
 const names=["ref","row","col","reuse","one_header_fast","two_axis"];const sums=Object.fromEntries(names.map(n=>[n,{loads:0,tests:0,score:0,wins:0,maxRegs:0}]));
 let pixels=0,comparisons=0,mismatches=0,marked=0,normal=0;
 const pop=x=>{let n=0;while(x){x&=x-1;n++}return n};
 for(let pass=0;pass<500;pass++){
  const w=[128,255,256,511,512,1023,1024,1537,2048][pass%9],h=[64,127,256,513,1024][pass%5],tw=(w+3)>>2,th=(h+3)>>2;
  const mode=pass%5,loadCost=4+unit()*36,testCost=.3+unit()*2,regCost=unit()*2;
  let pscore=Object.fromEntries(names.map(n=>[n,0]));
  for(let i=0;i<256;i++){
   let x=2+rnd()%(w-5),y=2+rnd()%(h-5);if(mode===1)x=(x&~3)+3;if(mode===2)y=(y&~3)+3;if(mode===3){x=(x&~3)+3;y=(y&~3)+3}
   x=Math.min(w-3,x);y=Math.min(h-3,y);
   const coords=[[x,y],[x+1,y],[x,y+1],[x+1,y+1]];
   const ids=coords.map(([a,b])=>Math.floor((Math.floor(b/4)*tw+Math.floor(a/4))/2));
   const headers=new Map();
   for(const id of ids)if(!headers.has(id))headers.set(id,[rnd()%65536,rnd()&65535,rnd()%65536,rnd()&65535]);
   const receiver=F(unit()*100),sx=F(unit()*2-1),sy=F(unit()*2-1),bias=F(.005+unit()*.09),fx=F(unit()),fy=F(unit());
   const depths=coords.map(()=>Array.from({length:5},()=>F(unit()*100)));
   function cell(j,meta){const [a,b]=coords[j],tile=Math.floor(b/4)*tw+Math.floor(a/4),comp=(tile&1)*2,mask=meta[comp+1],bit=1<<((b&3)*4+(a&3));let d=depths[j];
    const rx=F(receiver+F(F(sx)*F((j&1)-fx)+F(sy)*F((j>>1)-fy)));
    if(mask&bit){let index=Math.floor((tw*th+1023)/1024)*512+meta[comp]+pop(mask&(bit-1));if(!Number.isSafeInteger(index))throw Error("index");
     let r=[F(-sx-sy),F(sx-sy),F(-sx+sy),F(sx+sy)],z=0;for(let k=0;k<4;k++)z+=F(rx+F(.25*r[k]))<=F(d[k]+bias)?.25:0;return z}
    return rx<=F(d[4]+bias)?1:0;
   }
   const expected=ids.map((id,j)=>cell(j,headers.get(id)));
   if(i%2===0)marked+=expected.filter(v=>v>0&&v<1).length;normal+=4;
   for(const n of names){
    let loads=0,tests=0;const get=id=>{loads++;return headers.get(id)};const eq=(a,b)=>{tests++;return a===b};
    let a,b,c,d,regs=0;
    if(n==="ref"){a=get(ids[0]);b=get(ids[1]);c=get(ids[2]);d=get(ids[3]);regs=1}
    if(n==="row"){a=get(ids[0]);b=eq(ids[1],ids[0])?a:get(ids[1]);c=get(ids[2]);d=eq(ids[3],ids[2])?c:get(ids[3]);regs=2}
    if(n==="col"){a=get(ids[0]);c=eq(ids[2],ids[0])?a:get(ids[2]);b=get(ids[1]);d=eq(ids[3],ids[1])?b:get(ids[3]);regs=2}
    if(n==="reuse"){a=get(ids[0]);b=eq(ids[1],ids[0])?a:get(ids[1]);c=eq(ids[2],ids[0])?a:eq(ids[2],ids[1])?b:get(ids[2]);d=eq(ids[3],ids[2])?c:eq(ids[3],ids[0])?a:eq(ids[3],ids[1])?b:get(ids[3]);regs=3}
    if(n==="one_header_fast"){a=get(ids[0]);if(eq(ids[0],ids[3]))b=c=d=a;else{b=get(ids[1]);c=get(ids[2]);d=get(ids[3])}regs=2}
    if(n==="two_axis"){a=get(ids[0]);b=eq(ids[1],ids[0])?a:get(ids[1]);c=eq(ids[2],ids[0])?a:get(ids[2]);d=eq(ids[3],ids[2])?c:eq(ids[3],ids[1])?b:get(ids[3]);regs=3}
    let vals=[a,b,c,d].map((m,j)=>cell(j,m));for(let j=0;j<4;j++){comparisons++;if(vals[j]!==expected[j])mismatches++}
    const s=sums[n];s.loads+=loads;s.tests+=tests;s.maxRegs=Math.max(s.maxRegs,regs);const cost=loads*loadCost+tests*testCost+(regs-1)*regCost;s.score+=cost;pscore[n]+=cost;
   }
   pixels++;
  }
  for(const n of names)if(pscore[n]<pscore.ref)sums[n].wins++;
 }
 if(mismatches)throw Error("mismatch");return {passes:500,pixels,comparisons,mismatches,partialVisibilitySamples:marked,sums,notes:"Synthetic header address/visibility oracle; costs randomized abstract load/test/register weights, no native timing."}
}
console.log(JSON.stringify(run(),null,2));
