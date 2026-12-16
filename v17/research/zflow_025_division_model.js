function run(){
 const buf=new ArrayBuffer(4),f=new Float32Array(buf),u=new Uint32Array(buf);
 function bits(x){f[0]=x;return u[0]}function fl(x){u[0]=x;return f[0]}
 const U=x=>x>>>0,pack=(s,e,m)=>{if(m>=0x1000000){m>>>=1;e++}return U(s|(e<<23)|(m&0x7fffff))};
 function wide(a,b){let a0=a&65535,a1=a>>>16,b0=b&65535,b1=b>>>16,low0=U(a0*b0),mid=U(a0*b1+a1*b0),lo=U(low0+(mid<<16));return [lo,U(a1*b1+(mid>>>16)+(lo<low0?1:0))]}
 let seed=0x025abcd, count=0,power=0,fallback=0,attempts=0,far=0;function rnd(){seed=U(Math.imul(seed,1664525)+1013904223);return seed}
 for(let pass=0;pass<1000;pass++)for(let j=0;j<1000;j++){
  const ea=1+rnd()%254,eb=1+rnd()%254,ma=0x800000|(rnd()&0x7fffff),mb=j%5===0?0x800000:j%5===1?0xffffff:0x800000|(rnd()&0x7fffff);
  const a=U((rnd()&0x80000000)|(ea<<23)|(ma&0x7fffff)),b=U((rnd()&0x80000000)|(eb<<23)|(mb&0x7fffff)),sh=+(ma<mb),e=ea-eb+127-sh;
  if(e<=0||e>=254)continue;
  const expected=bits(fl(a)/fl(b)),sign=(a^b)&0x80000000;count++;
  if(mb===0x800000){power++;if(pack(sign,e,ma)!==expected)throw Error("power");}
  // Deliberately perturb the native estimate, including rare large errors.
  const perturb=j%19===0?((j%2)?400000:-400000):j%9-4;
  const qb=U((expected&0x7fffffff)+perturb)&0x7fffffff,qe=qb>>>23,qm=(qb&0x7fffff)|0x800000;
  let m=qe===e?qm:qe===e+1?0x1000000:qe===e-1?qm>>>1:0,result=null;
  const shift=23+sh,nlo=U(ma<<shift),nhi=ma>>>(32-shift);
  if(m>=0x7ffffe&&m<=0x1000002)for(let k=0;k<3;k++){
   attempts++;const [pl,ph]=wide(m,mb),lo=U(nlo-pl),hi=U(nhi-ph-(nlo<pl?1:0)),neg=(hi|0)<0,small=neg?hi===0xffffffff&&lo!==0:hi===0,mag=neg?U(-lo):lo,half=mb>>>1;
   const bad=!small||mag>half||(mag===half&&(mb&1)===0&&(m&1)!==0);
   if(!small)far++;
   if(bad){m+=neg?-1:1;continue}
   result=pack(sign,e,m);break;
  }
  if(result===null){fallback++;let r=ma<<sh;m=0;for(let k=0;k<24;k++){m<<=1;if(r>=mb){m|=1;r-=mb}if(k!==23)r<<=1;}if(2*r>mb||(2*r===mb&&(m&1)))m++;result=pack(sign,e,m);}
  if(result!==expected)throw Error(`mismatch ${a} ${b} ${result} ${expected}`);
 }
 return {passes:1000,generated:1000000,normalChecked:count,powerChecked:power,correctionAttempts:attempts,wideResiduals:far,fallbacks:fallback,mismatches:0};
}
console.log(JSON.stringify(run(), null, 2));
