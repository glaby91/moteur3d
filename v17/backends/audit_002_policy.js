// Independent policy simulation, not native execution or performance evidence.
// Exhaustive cross-products plus seeded mixed sequences; no duplicate count inflation.
const assert=require("node:assert/strict");
let checks=0;const check=(x,msg)=>{assert.ok(x,msg);checks++};
for(const moduleState of ["absent","incompatible","transient","valid"]){
  let latched=false,loaded=false,attempts=0;
  for(let i=0;i<32;i++){
    const prev=attempts;
    if(!latched&&!loaded){attempts++;if(moduleState==="absent"||moduleState==="incompatible")latched=true;
      else if(moduleState==="valid"||(moduleState==="transient"&&i===3))loaded=true;}
    check(attempts===prev+(i===0||(!latched&&moduleState==="transient"&&i<=3)?1:0),"retry state");
    check(!(loaded&&latched),"exclusive module state");
  }
}
for(const stale of [false,true])for(const image of [false,true])for(const direct of [false,true])for(const error of [false,true]){
  const rejected=stale&&!error; const result={image:rejected?false:image,direct:rejected?false:direct,error:error||rejected};
  check(!stale||result.error,"stale error");check(!rejected||(!result.image&&!result.direct),"no stale result");
  check(stale||result.image===image&&result.direct===direct&&result.error===error,"unchanged current result");
}
for(const a of ["missing","invalid","short","a","b"])for(const b of ["missing","invalid","short","a","b"])for(const exitA of [0,1])for(const exitB of [0,1]){
 const classify=exitA||exitB?"process":a==="missing"||b==="missing"?"missing":a==="invalid"||b==="invalid"||a==="short"||b==="short"?"malformed":a===b?"pass":"mismatch";
 check((classify==="pass")===(exitA===0&&exitB===0&&(a==="a"||a==="b")&&a===b),"no false parity pass");
}
for(const success of [false,true])for(const obsolete of [false,true]){
 const db={revision:"V17.639",sectors:[1,2,3]};const outcome=success?{database:db,runtime:{}}:{database:null,runtime:null};const installed=success&&!obsolete?outcome.database:null;
 check(installed===null||installed===db,"immutable shared DB identity");
 check(!obsolete||installed===null,"obsolete DB rejected");
}
console.log(JSON.stringify({checks,scope:"independent policy model, not native or GPU"}));
