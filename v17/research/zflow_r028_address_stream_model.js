function run(){
 let seed=0x270520,tests=0,fail=0,triangles=0,divmodOld=0,divmodNew=0,carry=0;function r(){seed^=seed<<13;seed^=seed>>>17;seed^=seed<<5;return seed>>>0}
 for(let p=0;p<500;p++){
  const w=5+r()%4092,side=2+r()%2047,h=5+r()%4092;
  for(let i=0;i<256;i++){
   const x=r()%(side-1),y=r()%(side-1),idx=y*side+x;
   const a=[idx,idx+1,idx+side,idx+side+1].map(n=>[n%w,Math.floor(n/w)+h]);
   const q0=Math.floor(idx/w),r0=idx%w,q2=Math.floor((idx+side)/w),r2=(idx+side)%w;
   const next=(q,v)=>v===w-1?[0,q+1+h]:[v+1,q+h];
   const b=[[r0,q0+h],next(q0,r0),[r2,q2+h],next(q2,r2)];
   for(let j=0;j<4;j++){tests++;if(a[j][0]!==b[j][0]||a[j][1]!==b[j][1])fail++}
   divmodOld+=8;divmodNew+=4;carry+=2;
  }
  const n=1+r()%512,order=Array.from({length:n},(_,k)=>k);
  for(let k=n-1;k>0;k--){let j=r()%(k+1);[order[k],order[j]]=[order[j],order[k]]}
  const vertices=Array.from({length:n*3},(_,k)=>[k,r(),r(),r()]);
  const streamed=order.flatMap(k=>vertices.slice(k*3,k*3+3));
  const indices=order.flatMap(k=>[k*3,k*3+1,k*3+2]);
  for(let j=0;j<indices.length;j++){tests++;if(streamed[j]!==vertices[indices[j]])fail++}
  triangles+=n;
 }
 if(fail)throw Error("mismatch");return{passes:500,tests,fail,triangles,divmodOld,divmodNew,carry,transparentVertexBytes:triangles*132,transparentIndexBytes:triangles*12,scope:"Integer packed global shadow coordinates and transparent vertex order; 44-byte vertex confirmed by GpuVertex static_assert. No GPU timing; bytes are theoretical per reordered stream, not total traffic."}
}
console.log(JSON.stringify(run(),null,2));
