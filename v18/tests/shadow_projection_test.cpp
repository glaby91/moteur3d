#include "src/m3d_zshadow005.h"
#include "src/m3d_zshadow006.h"
#include <cmath>
#include <cstdio>

int main() {
    using namespace m3d;
    const auto close=[](float a,float b){return std::isfinite(a)&&std::abs(a-b)<0.0002f;};
    const V lights[]={{0,1,0},{.4f,.8f,-.3f},{-.9f,.13f,.3f},{.9f,.08f,-.2f}};
    const V normals[]={{0,1,0},{1,0,0},{.3f,.6f,.7f}};
    Scene scene;
    for(V direction:lights){
        ShadowMap map;zshadow::fit(map,scene,direction);
        const V l=zshadow::direction(map),r=shadowDualRight(map),u=shadowDualUp(map);
        if(!close(dot(map.right,r),1)||!close(dot(map.up,r),0)||
           !close(dot(map.right,u),0)||!close(dot(map.up,u),1)||
           !close(dot(l,r),0)||!close(dot(l,u),0)){
            std::fprintf(stderr,"Invalid shadow projection basis\n");return 1;
        }
        for(V n:normals){
            const float nl=dot(n,l);
            if(std::abs(nl)<.05f*length(n))continue;
            for(float dx:{-.25f,.25f})for(float dy:{-.25f,.25f}){
                const V lateral=r*dx+u*dy;
                // Intersect a plane through the receiver independently.
                const float along=-dot(n,lateral)/nl;
                const float slopeDepth=dot(n,r)*dx/nl+dot(n,u)*dy/nl;
                if(!close(-along,slopeDepth)){
                    std::fprintf(stderr,"Receiver plane depth mismatch\n");return 2;
                }
            }
        }
    }
    struct FilterSample { float input, expected; };
    const FilterSample samples[]={{0.f,0.f},{.22f,0.f},{.36f,.15625f},
                                  {.5f,.5f},{.64f,.84375f},{.78f,1.f},{1.f,1.f}};
    for(const auto& sample:samples){
        if(!close(zshadow005::filterGlobalVisibility(sample.input,true),sample.expected)||
           !close(zshadow005::filterGlobalVisibility(sample.input,false),sample.input)){
            std::fprintf(stderr,"Global shadow filter mismatch at %f\n",sample.input);return 4;
        }
    }
    ShadowMap atlas;atlas.width=8;atlas.size=8;atlas.span=4;
    atlas.d.assign(64,20.f);atlas.edgeRefined=atlas.edgeRequested=1;atlas.edgeAtlasHeight=2;
    atlas.edgeAtlas.resize(2*shadowEdgeAtlasWidth);
    const unsigned x=2,y=3,bit=1u<<(y*4+x);
    atlas.edgeAtlas[0][0]=0;atlas.edgeAtlas[0][1]=float(bit);
    const float receiver=5.f,rx=.4f,ry=.8f;
    const float offsets[]={-.25f*rx-.25f*ry,.25f*rx-.25f*ry,
                           -.25f*rx+.25f*ry,.25f*rx+.25f*ry};
    for(unsigned i=0;i<4;++i)
        atlas.edgeAtlas[shadowEdgeAtlasWidth][i]=receiver+offsets[i]+(i%2?-.01f:.01f);
    if(!close(zshadow006::cell(atlas,x,y,receiver,rx,ry,0,nullptr),.5f)){
        std::fprintf(stderr,"Shadow subcell ordering mismatch\n");return 3;
    }
    return 0;
}
