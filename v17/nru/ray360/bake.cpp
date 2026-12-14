// NRU015. Each sample starts outside the model and travels toward its local origin.
#include "../sphere_matrix014.h"
#include <fstream>
#include <iostream>
#include <string>
using namespace nru014;
struct Face { V a,b,c,n; double h; };
struct Pixel {float radius; signed char x,y,z; unsigned char alpha;};
static_assert(sizeof(Pixel)==8,"layout");
V direction(double u,double v){
    return {cos(v)*sin(u),sin(v),cos(v)*cos(u)};
}
int main(int argc,char** argv) try {
    if(argc<3 || argc>6) throw std::runtime_error("bake file.tri file.bin [width=16384] [grid=8] [reference=0]");
    int w=argc>3?std::stoi(argv[3]):16384, h=w/2, k=argc>4?std::stoi(argv[4]):8;
    bool reference=argc>5 && std::stoi(argv[5]);
    if(w<16||w>16384||w%2||k<1||k>8) throw std::runtime_error("invalid resolution");
    std::ifstream in(argv[1]);
    if(!in) throw std::runtime_error("input");
    std::vector<Face> faces;
    V a,b,c;
    while(in>>std::ws && !in.eof()){
        if(!(in>>a.x>>a.y>>a.z>>b.x>>b.y>>b.z>>c.x>>c.y>>c.z)) throw std::runtime_error("bad triangle");
        V n=cross(b-a,c-a);
        if(dot(n,n)<1e-30) continue;
        n=unit(n);
        if(dot(n,a)<0){std::swap(b,c);n=n*(-1);}
        double r=dot(n,a);
        if(r<=1e-14) continue;
        faces.push_back({unit(cross(a,b)),unit(cross(b,c)),unit(cross(c,a)),n,r});
    }
    if(faces.empty()) throw std::runtime_error("no radial surface");
    std::ofstream out(argv[2],std::ios::binary);
    out.exceptions(std::ios::failbit|std::ios::badbit);
    out.write("NR15",4);
    for(int v:{w,h,k*k}) out.write(reinterpret_cast<char*>(&v),4);
    const double step=2*pi/w;
    std::vector<double> sx(w*k),cx(w*k);
    for(int i=0;i<w*k;i++){
        double u=(i+.5)*step/k-pi;
        sx[i]=sin(u);cx[i]=cos(u);
    }
    const int tile=std::clamp(w/64,2,32), band=256;
    std::vector<Pixel> data(w*band);
    for(int start=0;start<h;start+=band){
        const int stop=std::min(start+band,h);
        #pragma omp parallel for schedule(dynamic)
        for(int t=0;t<((stop-start+tile-1)/tile)*((w+tile-1)/tile);t++){
            int y0=start+t/((w+tile-1)/tile)*tile,x0=t%((w+tile-1)/tile)*tile;
            V mid=direction((x0+tile*.5)*step-pi,pi*.5-(y0+tile*.5)*step);
            // Chord distance is bounded by the sum of latitude and longitude changes.
            double margin=tile*step+1e-10;
            std::vector<const Face*> active;
            for(auto& f:faces)
                if(reference||(dot(mid,f.a)>=-margin&&dot(mid,f.b)>=-margin&&dot(mid,f.c)>=-margin))
                    active.push_back(&f);
            for(int y=y0;y<std::min(y0+tile,stop);y++){
                double sy[8],cy[8];
                for(int j=0;j<k;j++){
                    double v=pi*.5-(y+(j+.5)/k)*step;
                    sy[j]=sin(v);cy[j]=cos(v);
                }
                for(int x=x0;x<std::min(x0+tile,w);x++){
                    double sum=0; V normals{}; int hits=0;
                    for(int j=0;j<k;j++) for(int i=x*k;i<(x+1)*k;i++){
                        V d{cy[j]*sx[i],sy[j],cy[j]*cx[i]};
                        double farthest=0; const Face* win=nullptr;
                        for(auto f:active){
                            if(dot(d,f->a)<-1e-12||dot(d,f->b)<-1e-12||dot(d,f->c)<-1e-12) continue;
                            double den=dot(d,f->n);
                            if(den<=0) continue;
                            double r=f->h/den;
                            if(r>farthest){farthest=r;win=f;}
                        }
                        if(win){sum+=farthest; normals=normals+win->n; ++hits;}
                    }
                    Pixel p{};
                    if(hits){
                        auto q=[](double v){return static_cast<signed char>(std::round(v*127));};
                        V n=unit(normals);
                        p={float(sum/hits),q(n.x),q(n.y),q(n.z),static_cast<unsigned char>((255*hits+k*k/2)/(k*k))};
                    }
                    data[(y-start)*w+x]=p;
                }
            }
        }
        out.write(reinterpret_cast<char*>(data.data()),(stop-start)*w*sizeof(Pixel));
    }
    out.close();
    std::cout<<faces.size()<<" faces, "<<1LL*w*h*k*k<<" samples\n";
} catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
