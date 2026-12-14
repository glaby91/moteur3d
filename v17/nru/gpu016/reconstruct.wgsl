// A single dispatch per bank and LOD. The reference mesh is never bound here.
struct Grid { cols:u32, inputCols:u32, width:u32, pad:u32 }
struct Vertex { pos:vec4f, norm:vec4f }
@group(0) @binding(0) var<uniform> g:Grid;
@group(0) @binding(1) var<storage,read> pixels:array<vec2u>;
@group(0) @binding(2) var<storage,read_write> verts:array<Vertex>;
@group(0) @binding(3) var<storage,read_write> idx:array<u32>;

fn sampleId(i:u32)->vec2u{
    let step=g.inputCols/g.cols;
    return vec2u(i%g.cols,i/g.cols)*step+vec2u(step/2u);
}
fn pixel(i:u32)->vec2u{
    let xy=sampleId(i);
    return pixels[xy.y*g.inputCols+xy.x];
}
fn rawRadius(i:u32)->f32{
    let p=pixel(i);
    return select(0.,bitcast<f32>(p.x),(p.y>>24u)>=128u);
}
// Extend the support grid by one cell. The fine mask clips the contour.
fn radius(i:u32)->f32{
    let r=rawRadius(i);
    if r>0. {return r;}
    let x=i%g.cols;
    let y=i/g.cols;
    let next=(x+1u)%g.cols;
    let prev=(x+g.cols-1u)%g.cols;
    let up=max(y,1u)-1u;
    let down=min(y+1u,g.cols/2u-1u);
    let horiz=max(rawRadius(y*g.cols+prev),rawRadius(y*g.cols+next));
    let vert=max(rawRadius(up*g.cols+x),rawRadius(down*g.cols+x));
    return max(horiz,vert);
}
fn emit(k:u32,a:u32,b:u32,c:u32){
    let r=vec3f(radius(a),radius(b),radius(c));
    let large=max(r.x,max(r.y,r.z));
    let small=min(r.x,min(r.y,r.z));
    let ok=small>0.75*large;
    idx[k]=a;
    idx[k+1u]=select(a,b,ok);
    idx[k+2u]=select(a,c,ok);
}
@compute @workgroup_size(64)
fn build(@builtin(global_invocation_id) id:vec3u){
    let i=id.x;
    let count=g.cols*(g.cols/2u);
    if i>=count {return;}
    let step=g.width/g.inputCols;
    let xy=vec2f(sampleId(i)*step+vec2u(step/2u))+vec2f(0.5);
    let uv=xy*(6.28318530718/f32(g.width));
    let a=uv.x-3.14159265359;
    let b=1.57079632679-uv.y;
    let d=vec3f(cos(b)*sin(a),sin(b),cos(b)*cos(a));
    verts[i].pos=vec4f(d*radius(i),1.);
    verts[i].norm=vec4f(unpack4x8snorm(pixel(i).y).xyz,0.);
    if i+g.cols<count {
        let j=select(i+1u,i+1u-g.cols,(i+1u)%g.cols==0u);
        emit(6u*i,i,i+g.cols,j);
        emit(6u*i+3u,j,i+g.cols,j+g.cols);
    }
}
