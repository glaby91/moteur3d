#include "m3d_directx11_mesh.h"
#include <iostream>

// The mesh builder asks the scene for a material only for the legacy grid.
namespace m3d {
int groundMaterial(const Scene&, V) { return 0; }
}

int main() {
    using namespace m3d;
    using namespace m3d::d3d11;
    Scene authored;
    Obj bounds{};
    bounds.mn={-260.f,-3.f,-118.f};
    bounds.mx={260.f,25.f,420.f};
    authored.obj.push_back(bounds);
    authored.finiteGround=true;
    MeshBuilder mesh;
    mesh.tri({0,0,0},{1,0,0},{0,0,1},{0,1,0},{0,1,0},{0,1,0},0,0,1,0,0,1,0);
    mesh.ground(authored);
    if(mesh.vertices.size()!=3 || !mesh.transparent.empty() || mesh.limitExceeded) {
        std::cerr << "Authored scene generated a fallback grid.\n";
        return 1;
    }

    Scene legacy;
    legacy.obj.push_back(Obj{});
    MeshBuilder fallback;
    fallback.ground(legacy);
    if(fallback.vertices.size()!=16u*16u*6u || fallback.limitExceeded) {
        std::cerr << "Legacy ground was not generated as expected.\n";
        return 2;
    }

    MeshBuilder limited;
    limited.vertexLimit=3;
    limited.tri({0,0,0},{1,0,0},{0,0,1},{0,1,0},{0,1,0},{0,1,0},0,0,1,0,0,1,0);
    limited.tri({0,0,0},{1,0,0},{0,0,1},{0,1,0},{0,1,0},{0,1,0},0,0,1,0,0,1,0);
    if(!limited.limitExceeded || limited.vertices.size()!=3) return 3;
    MeshBuilder groundLimited;
    groundLimited.vertexLimit=6;
    groundLimited.tri({0,0,0},{1,0,0},{0,0,1},{0,1,0},{0,1,0},{0,1,0},0,0,1,0,0,1,0);
    groundLimited.ground(legacy);
    if(!groundLimited.limitExceeded || groundLimited.vertices.size()!=6) {
        std::cerr << "Legacy ground overflow was not reported.\n";
        return 4;
    }
    return 0;
}
