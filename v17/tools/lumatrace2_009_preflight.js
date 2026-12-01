'use strict';
const assert=require('node:assert/strict');
// Independent model, mirrors intended P4/P6 policy; no GPU or native timing.
function level(b,d,old,known,p6){
 if(!Number.isFinite(d)||d<0||b===0||b>(p6?4:3))return 1;
 if(b===(p6?4:3))return 2;
 const c=p6?[0,10,30,45][b]:[0,15,60][b];
 return d<(c*(known?(old===2?1.05:.95):1))**2?2:1;
}
let checks=0,seed=9009;const rand=()=>((seed=(Math.imul(seed,1664525)+1013904223)>>>0)/4294967296);
for(let i=0;i<200000;i++){
 const a=rand()*4,d=rand()*180,old=i%2+1,known=i%3!==0;
 const b4=a<=.25?0:a<=.5?1:a<=1?2:3,b6=a<=.25?0:a<=.5?1:a<=1?2:a<=2?3:4;
 const p4=level(b4,d*d,old,known,false),p6=level(b6,d*d,old,known,true);
 assert.ok(p6<=p4);assert.ok(p6>=1&&p6<=2);
 if(a>2)assert.equal(p6,p4);
 checks++;
}
for(const b of [1,2,3]){
 const c=[0,10,30,45][b];assert.equal(level(b,(c*.99)**2,1,true,true),1);
 assert.equal(level(b,(c*1.01)**2,2,true,true),2);
 assert.equal(level(b,(c*.94)**2,1,true,true),2);
 assert.equal(level(b,(c*1.06)**2,2,true,true),1);checks+=4;
}
for(const x of [NaN,Infinity,-1])for(let b=0;b<=4;b++){assert.equal(level(b,x,1,false,true),1);checks++;}
for(let a=0;a<256;a++){const target=a>=1&&a<=4?a-1:0;assert.ok(target>=0&&target<=3);checks++;}
console.log(JSON.stringify({checks,scope:'independent policy model, not native rendering'}));
