// Reuse the standalone ZE2 optical reference without linking Qt or WARP.
#define main ze2_proxy_reference_main
#include "../escargot/spiral_proxy2_bench.cpp"
#undef main
using namespace zeproxy;
using Meshes=std::array<Mesh,3>;

// Same samples along both sides of every chart edge. Interior diagonal chosen
// against the spiral bank at the midpoint. No extra surface acquisitions.
Mesh sampled(const Bank& bank,int n){
    check(n>=2&&n<=16,"chart grid");
    Mesh out;
    auto grid=[&](int i){return (high*i+n/2)/n;};
    const auto cells=spiral(n);
    for(const auto& face:bank.faces){
        auto point=[&](int x,int y){return face[size_t(y)*(high+1)+x];};
        auto base=uint32_t(out.vertices.size());
        for(int y=0;y<=n;++y)for(int x=0;x<=n;++x){
            V p=point(grid(x),grid(y));out.vertices.push_back({p,p});
        }
        for(auto xy:cells){
            int x=xy[0],y=xy[1];
            unsigned a=base+unsigned(y*(n+1)+x),b=a+1,c=a+n+1,d=c+1;
            int sx=grid(x)+grid(x+1),sy=grid(y)+grid(y+1);
            V mid=(point(sx/2,sy/2)+point((sx+1)/2,sy/2)+
                   point(sx/2,(sy+1)/2)+point((sx+1)/2,(sy+1)/2))*.25;
            auto error=[&](unsigned i,unsigned j){
                V delta=(out.vertices[i].p+out.vertices[j].p)*.5-mid;
                return dot(delta,delta);
            };
            if(error(a,d)<=error(b,c)){
                out.triangles.push_back({a,b,d});out.triangles.push_back({a,d,c});
            }else{
                out.triangles.push_back({a,b,c});out.triangles.push_back({b,d,c});
            }
        }
    }
    check(out.triangles.size()==size_t(12*n*n),"invalid LOD cost");
    return out;
}
struct Pose {Mirror mirror;V eye;int w;};
Pose pose(int route,int w,int i,int count,double phase){
    double a=2*pi*(i+phase)/count;
    double b=.32*std::cos(a+.13+route);
    double x=.15*std::sin(2*a),y=.10*std::cos(a);
    return {{{x,y,0},{std::cos(b),0,-std::sin(b)},{0,1,0},{std::sin(b),0,std::cos(b)},1.35},
            {2.1*std::cos(a),.85*std::sin(a),4.+.45*std::cos(2*a+.2)},w};
}
struct Quality {
    double iou,recall,mae,depth;
    explicit Quality(const Metric& m):iou(double(m.inter)/m.uni),recall(double(m.owner)/m.foreground),
        mae(m.err/(3*m.n)),depth(m.depth/m.owner){}
    bool ok()const{return iou>=.97&&recall>=.97&&mae<=.25&&depth<=.012;}
};
int main(){
    std::array<Bank,3> bank{{Bank(0),Bank(1),Bank(2)}};
    std::vector<Obj> objects{{0,{-1.15,-.15,4.2},{.8,.22,.85},.5},
        {1,{.65,.1,4.8},{.95,.95,.95},0},{2,{-.15,.6,6.1},{.8,1.1,.8},.4}};
    Meshes reference{bank[0].mesh(high),bank[1].mesh(high),bank[2].mesh(high)};
    Meshes original{bank[0].mesh(1),bank[1].mesh(8),bank[2].mesh(8)},best=original;
    auto image=[&](Pose p,const Meshes& meshes){return render(p.w,p.mirror,p.eye,objects,meshes);};
    std::cout<<"phase,route,width,sphere,irregular,triangles,iou,recall,mae,depth,pass\n";
    bool passed=true;
    for(int route=0;route<4;++route){
        // Pick a stable pair once on 32 calibration poses, then reuse it for
        // all resolutions. Calibration and evaluation angles are disjoint.
        std::vector<std::vector<Pixel>> truth;
        for(int k=0;k<32;++k)truth.push_back(image(pose(route,96,k,32,.5),reference));
        int cost=1548,chosenA=8,chosenB=8;
        best=original;
        auto report=[&](const char* phase,int w,int a,int b,int count,Quality q){
            std::cout<<phase<<','<<route<<','<<w<<','<<a<<','<<b<<','<<count<<','<<q.iou<<','<<q.recall<<','<<q.mae<<','<<q.depth<<','<<q.ok()<<'\n';
        };
        double bestError=1e9;
        for(int a=4;a<=9;++a)for(int b=5;b<=10;++b){
            Meshes test{original[0],sampled(bank[1],a),sampled(bank[2],b)};
            Metric samples;
            for(int k=0;k<32;++k)compare(samples,image(pose(route,96,k,32,.5),test),truth[k]);
            Quality q(samples);int count=12*(1+a*a+b*b);
            report("calibration",96,a,b,count,q);
            if(q.ok()&&q.mae<=.225&&q.depth<=.011&&(count<cost||(count==cost&&q.mae<bestError))){
                best=std::move(test);cost=count;chosenA=a;chosenB=b;bestError=q.mae;
            }
        }
        for(int w:{32,64,96,128}){
            Metric oldMetric,newMetric;
            for(int i=0;i<64;++i){
                auto p=pose(route,w,i,64,.37);auto dense=image(p,reference);
                compare(oldMetric,image(p,original),dense);compare(newMetric,image(p,best),dense);
            }
            report("baseline",w,8,8,1548,Quality(oldMetric));
            report("holdout",w,chosenA,chosenB,cost,Quality(newMetric));
            passed=passed&&Quality(newMetric).ok();
        }
    }
    return passed?0:1;
}
