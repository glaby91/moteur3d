// Structural upper bound for pending-node stack; no ray math or GPU timings.
function run(){
 let seed=17025; const rand=()=>{seed=(Math.imul(seed,1664525)+1013904223)>>>0;return seed/4294967296};
 let nodes=0,traversals=0,violations=0,exactWorst=0,maxBound=0,shortSafe=0;
 function build(depth){nodes++;const kids=[];if(depth>0&&rand()<.72){const n=2+Math.floor(rand()*3);for(let i=0;i<n;i++)kids.push(build(depth-1));}const bound=kids.length?kids.length-1+Math.max(...kids.map(k=>k.bound)):1;return {kids,bound}}
 for(let t=0;t<1000;t++){
  const tree=build(2+Math.floor(rand()*8));maxBound=Math.max(maxBound,tree.bound);shortSafe+=+(tree.bound<=16);
  for(let p=0;p<100;p++){let stack=[tree],peak=1;while(stack.length){let n=stack.pop();let ks=n.kids.filter(()=>rand()<.8);for(let i=ks.length-1;i>0;i--){let j=Math.floor(rand()*(i+1));[ks[i],ks[j]]=[ks[j],ks[i]];}stack.push(...ks);peak=Math.max(peak,stack.length);}violations+=+(peak>tree.bound);traversals++}
  let stack=[tree],peak=1;while(stack.length){const n=stack.pop();const ks=[...n.kids].sort((a,b)=>a.bound-b.bound);stack.push(...ks);peak=Math.max(peak,stack.length);}exactWorst+=+(peak===tree.bound);
 }
 if(violations||exactWorst!==1000)throw Error("bound mismatch");
 return {trees:1000,nodes,traversals,violations,exactWorst,maxBound,shortSafe};
}
console.log(JSON.stringify(run(),null,2));
