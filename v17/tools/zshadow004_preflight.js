function preflight(){
 let seed=47004,checks=0,worst=0;function rng(){seed^=seed<<13;seed^=seed>>>17;seed^=seed<<5;return(seed>>>0)/4294967296}function ri(a,b){return a+Math.floor(rng()*(b-a+1))}function ck(x){checks++;if(!x)throw Error("Z Shadow 004 preflight failed "+checks)}function pop(x){let n=0;for(;x;x&=x-1)n++;return n}
 const maxCells=262144,W=512;
 for(let pass=0;pass<1000;pass++){
  const w=ri(5,99),h=ri(5,99),tw=Math.ceil(w/4),th=Math.ceil(h/4),tiles=tw*th,headers=Math.ceil(tiles/1024),marks=new Uint8Array(w*h),known=new Int32Array(w*h).fill(-1);
  for(let i=0;i<marks.length;i++)marks[i]=rng()<.22?1:0;
  let n=0;const meta=new Float32Array(headers*W*4);for(let y=0;y<th;y++)for(let x=0;x<tw;x++){let t=y*tw+x,c=(t>>1)*4+(t&1)*2;meta[c]=n;let mask=0;for(let j=0;j<4;j++)for(let i=0;i<4;i++){let px=x*4+i,py=y*4+j;if(px<w&&py<h&&marks[py*w+px]){mask|=1<<(j*4+i);known[py*w+px]=n++}}meta[c+1]=mask;}
  const rows=headers+Math.ceil(n/W);
  for(let y=0;y<h;y++)for(let x=0;x<w;x++){let t=(y>>2)*tw+(x>>2),c=(t>>1)*4+(t&1)*2,mask=meta[c+1]>>>0,b=1<<((y&3)*4+(x&3)),index=(mask&b)?meta[c]+pop(mask&(b-1)):-1;ck(index===known[y*w+x]);if(index>=0){let a=headers*W+index;ck(a<rows*W&&a>=headers*W&&index<n)}}
  // Preserve exact receiver-plane depth at each of the 4 subpositions.
  const rx=rng()*4-2,ry=rng()*4-2,td=1+rng()*1000,bias=.005+.000002*Math.abs(td),fx=rng(),fy=rng();
  let total=0;for(let j=0;j<2;j++)for(let i=0;i<2;i++){let weight=(i?fx:1-fx)*(j?fy:1-fy),r=td+rx*(i-fx)+ry*(j-fy);let visible=0;for(let y=0;y<2;y++)for(let x=0;x<2;x++){let p=r+rx*(x?.25:-.25)+ry*(y?.25:-.25),surface=td+rx*(i-fx+(x?.25:-.25))+ry*(j-fy+(y?.25:-.25));ck(Math.abs(p-surface)<1e-10);ck(p<=surface+bias);visible+=p<=surface+bias?.25:0;}total+=weight*visible;}ck(Math.abs(total-1)<1e-12);
  // Same cell values interpolate continuously across a tile or pixel-cell boundary.
  let a=rng(),b=rng(),c=rng(),d=rng(),e=rng(),f=rng(),t=rng(),eps=1e-7;
  const blend=(v00,v10,v01,v11,x,y)=>(1-x)*(1-y)*v00+x*(1-y)*v10+(1-x)*y*v01+x*y*v11;
  let diff=Math.abs(blend(a,b,c,d,1-eps,t)-blend(b,e,d,f,eps,t));worst=Math.max(worst,diff);ck(diff<=2*eps+1e-12);
 }
 for(const [w,h] of [[5,5],[1024,1024],[2048,1024],[4096,4096],[4095,4093]]){let tiles=Math.ceil(w/4)*Math.ceil(h/4),headers=Math.ceil(tiles/1024),rows=headers+Math.ceil(maxCells/W);ck(rows<=1536);ck(headers*W*2>=tiles);ck((rows*W-1)<16777216);ck(Math.fround(maxCells)===maxCells&&Math.fround(65535)===65535)}
 return {seed:47004,passes:1000,checks,worstBoundaryDelta:worst,scope:"Independent JS packing/receiver-plane/interpolation model, not native C++ or GPU execution."}
}
console.log(JSON.stringify(preflight(),null,2));
