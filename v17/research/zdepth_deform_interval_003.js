// Run with Node.js. Synthetic fixed-cone study, no GPU performance claim.
function run() {
  let s=3928; const r=()=>{s=(Math.imul(s,1664525)+1013904223)>>>0;return s/4294967296},u=(a,b)=>a+(b-a)*r();
  const dot=(a,b)=>a.reduce((v,x,i)=>v+x*b[i],0),p=[ [1,0,.5],[-1,0,.5],[0,1,.4],[0,-1,.4],[0,0,1] ],d=[0,0,0,0,8],margin=1e-8;
  function hidden(c,e){return p.every((n,i)=>dot(n,c)-dot(n.map(Math.abs),e)>d[i]+margin)}
  function interval(a,b){
    let lo=Math.min(Math.sin(a),Math.sin(b)),hi=Math.max(Math.sin(a),Math.sin(b));
    if(Math.ceil((a-Math.PI/2)/(2*Math.PI))<=Math.floor((b-Math.PI/2)/(2*Math.PI)))hi=1;
    if(Math.ceil((a+Math.PI/2)/(2*Math.PI))<=Math.floor((b+Math.PI/2)/(2*Math.PI)))lo=-1;
    return [lo,hi];
  }
  const cases=100000, stats={cases,global:0,tight:0,containmentFailures:0,lost:0};
  for(let i=0;i<cases;i++){
    const c=[u(-12,12),u(-8,8),u(5,35)],e=[u(.1,2),u(.1,2),u(.1,2)],amp=u(0,2),f=u(.1,4),phase=u(-10,10);
    const [lo,hi]=interval(phase-f*e[1],phase+f*e[1]);
    const g=hidden(c,[e[0]+amp,e[1],e[2]]),t=hidden([c[0]+amp*(lo+hi)/2,c[1],c[2]],[e[0]+amp*(hi-lo)/2,e[1],e[2]]);
    stats.global+=+g;stats.tight+=+t;stats.lost+=+(g&&!t);
    for(let k=0;k<=32;k++){const a=phase-f*e[1]+2*f*e[1]*k/32,v=Math.sin(a);if(v<lo-1e-12||v>hi+1e-12)stats.containmentFailures++}
  }
  if(stats.lost||stats.containmentFailures)throw Error(JSON.stringify(stats));
  return stats;
}
console.log(JSON.stringify(run(), null, 2));
