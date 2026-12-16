// Abstract 1-D interval model of exact nearest-hit/tie traversal; not GPU timings.
function run(){
 let seed=20025;const rand=()=>{seed=(Math.imul(seed,1664525)+1013904223)>>>0;return seed/4294967296};
 let nodesTotal=0,rays=0,errors=0,visRef=0,visNew=0;
 for(let t=0;t<1000;t++){
  const nodes=[];let primitive=0;
  function build(depth){
   const id=nodes.length;nodes.push(null);let n;
   if(depth===0||rand()<.3){let lo=Math.floor(rand()*100),hi=lo+Math.floor(rand()*15);n={lo,hi,k:[],p:primitive++,hit:lo+Math.floor(rand()*(hi-lo+1))};}
   else{const k=Array.from({length:2+Math.floor(rand()*3)},()=>build(depth-1));n={lo:Math.min(...k.map(x=>nodes[x].lo)),hi:Math.max(...k.map(x=>nodes[x].hi)),k};}
   n.escape=nodes.length;nodes[id]=n;return id;
  }
  build(2+Math.floor(rand()*5));nodesTotal+=nodes.length;
  for(let r=0;r<100;r++){
   const low=Math.floor(rand()*100),prev=Math.floor(rand()*primitive);
   function trace(stackless){let best=Infinity,p=Infinity,vis=0;let todo=[0],i=0;
    while(stackless?i<nodes.length:todo.length){
     const idx=stackless?i:todo.pop(),n=nodes[idx];vis++;
     if(n.hi<low||n.lo>best){if(stackless)i=n.escape;continue;}
     if(n.k.length){if(stackless)i=n.k[0];else todo.push(...n.k.slice().sort((a,b)=>nodes[b].lo-nodes[a].lo));}
     else{if(n.p!==prev&&n.hit>low&&(n.hit<best||(n.hit===best&&n.p<p))){best=n.hit;p=n.p;}if(stackless)i=n.escape;}
    }return {best,p,vis};
   }
   const a=trace(false),b=trace(true);rays++;errors+=+(a.best!==b.best||a.p!==b.p);visRef+=a.vis;visNew+=b.vis;
  }
 }
 if(errors)throw Error("stackless mismatch");
 return {trees:1000,nodesTotal,rays,errors,visRef,visNew};
}
console.log(JSON.stringify(run(),null,2));
