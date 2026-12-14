@group(0) @binding(1) var<storage,read> atlas:array<vec2u>;
fn lookup(p:vec3f,fallback:vec3f)->vec3f{
    let d=normalize(p);
    let w=u32(round(sqrt(2.*f32(arrayLength(&atlas)))));
    let u=atan2(d.x,d.z)*0.15915494309+0.5;
    let v=0.5-asin(clamp(d.y,-1.,1.))*0.31830988618;
    let x=u32(fract(u)*f32(w))%w;
    let y=min(u32(v*f32(w/2u)),w/2u-1u);
    let packed=atlas[y*w+x].y;
    if (packed>>24u)<128u { return normalize(fallback); }
    return normalize(unpack4x8snorm(packed).xyz);
}
struct Camera { eye:vec4f, right:vec4f, up:vec4f, forward:vec4f }
@group(0) @binding(0) var<uniform> cam:Camera;
struct Out { @builtin(position) clip:vec4f, @location(0) p:vec3f, @location(1) n:vec3f }
@vertex fn draw(@location(0) p:vec3f,@location(1) n:vec3f)->Out{
    let q=p-cam.eye.xyz;
    let z=dot(q,cam.forward.xyz);
    var o:Out;
    o.clip=vec4f(dot(q,cam.right.xyz),dot(q,cam.up.xyz),1.001*z-0.1001,z);
    o.p=p; o.n=n;
    return o;
}
// Same procedural sky, ground and directional light for A and B. Alpha stores range.
@fragment fn shade(in:Out)->@location(0) vec4f{
    let v=in.p-cam.eye.xyz;
    let n=lookup(in.p,in.n);
    let r=reflect(normalize(v),n);
    let sky=mix(vec3f(.84,.92,.99),vec3f(.06,.24,.52),clamp(r.y,0.,1.));
    let floor=mix(vec3f(.07,.12,.17),vec3f(.62,.54,.42),clamp(1.+r.y,0.,1.));
    let sun=pow(max(0.,dot(r,normalize(vec3f(-.5,.4,.7)))),48.);
    let rgb=mix(floor,sky,smoothstep(-.02,.02,r.y))+sun*vec3f(1.,.86,.55);
    return vec4f(min(rgb,vec3f(1.)),length(v));
}
