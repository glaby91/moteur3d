// Node.js; scalar error study, not a GPU benchmark.
function run(){
 let seed=25014;const rand=()=>{seed=(Math.imul(seed,1664525)+1013904223)>>>0;return seed/4294967296};
 const models={
  rounded:(x,n)=>x**Math.round(n),
  linear:(x,n)=>{let k=Math.floor(n),t=n-k,a=x**k;return a+(a*x-a)*t},
  rational:(x,n)=>1/(1+n*(1-x)+.5*n*(n+1)*(1-x)**2),
  exp:(x,n)=>Math.exp(-n*(1-x)),
  quadratic:(x,n)=>Math.exp(-n*((1-x)+.5*(1-x)**2)),
  cubic:(x,n)=>Math.exp(-n*((1-x)+.5*(1-x)**2+(1-x)**3/3))
 };
 const metrics=Object.fromEntries(Object.keys(models).map(k=>[k,{max:0,sum:0,over8bit:0,overHalf8bit:0}]));
 let samples=0;
 // Sweep 1000 material exponents with dense near-grazing and near-peak samples.
 for(let i=0;i<1000;i++){
   const n=8+112*rand();
   for(let j=0;j<=512;j++){
    const x=1-(j/512)**2,truth=x**n;
    for(const [k,f] of Object.entries(models)){
      const err=Math.abs(f(x,n)-truth),m=metrics[k];m.max=Math.max(m.max,err);m.sum+=err*err;m.over8bit+=+(err>1/255);m.overHalf8bit+=+(err>.5/255);
    }
    samples++;
   }
 }
 for(const m of Object.values(metrics)){m.rmse=Math.sqrt(m.sum/samples);delete m.sum;}
 // Independent identity: no change in association for local-light invariant.
 let exact=0;
 const F=Math.fround;
 for(let i=0;i<100000;i++){
   const rough=F(rand()),spec=F(rand()*2),auth=(rand()*32)|0,exponent=F(8+rand()*112),fresnel=F(rand());
   const pointPower=auth&16?exponent:Math.max(8,Math.min(120,exponent));
   const pointStrength=auth&8?spec:Math.max(spec,F(.035));
   const fresnelScale=F(F(.88)+F(F(.22)*fresnel));
   const h=F(rand()),edge=F(rand()),intensity=F(rand()*10),beam=F(rand());
   const term=(p,s,f)=>F(F(F(F(F(F(F(h**p)*s)*edge)*edge)*intensity)*F(.27))*beam)*f;
   const a=term(auth&16?exponent:Math.max(8,Math.min(120,exponent)),auth&8?spec:Math.max(spec,F(.035)),F(F(.88)+F(F(.22)*fresnel)));
   const b=term(pointPower,pointStrength,fresnelScale);
   if(Object.is(a,b))exact++;
 }
 if(exact!==100000)throw Error("hoisting mismatch");
 return {samples,metrics,exactHoistCases:exact};
}
console.log(JSON.stringify(run(), null, 2));
