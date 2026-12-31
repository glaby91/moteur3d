// Vulkan geometry parity check: GPU-independent CPU regression.
// All failures must be actionable in GitHub Actions logs (including the return code).
#include "m3d_engine.h"
#include "m3d_vulkan_mesh.h"
#include <cmath>
#include <exception>
#include <iostream>
// Local ground-material fixture only: avoids importing the entire V16 engine DLL
// into this geometry-only test. The renderer itself continues using the real
// groundMaterial() implementation from m3d_intersection.cpp.
namespace m3d {
int groundMaterial(const Scene&, V) { return 0; }
}
int main() {
    try {
        std::cout << "Starting GPU-independent Vulkan mesh test" << std::endl;
        using MeshBuilder=m3d::vkmesh::MeshBuilder;
        constexpr size_t limit=MeshBuilder::maxVertexCount;
        if(MeshBuilder::cannotAppendTriangle(limit-3u,0u) ||
           !MeshBuilder::cannotAppendTriangle(limit,0u) ||
           MeshBuilder::cannotAppendTriangle(limit-6u,1u) ||
           !MeshBuilder::cannotAppendTriangle(limit-6u,2u) ||
           MeshBuilder::cannotAppendTriangle(0u,1u,6u) ||
           !MeshBuilder::cannotAppendTriangle(0u,2u,6u) ||
           !MeshBuilder::cannotAppendTriangle(1u,0u,limit)) {
            std::cerr << "FAIL [0] Vulkan triangle capacity boundary" << std::endl;
            return 10;
        }
        MeshBuilder bounded(3u);
        const auto appendProbe=[&](){
            bounded.tri({0,0,0},{1,0,0},{0,1,0},
                        {0,0,1},{0,0,1},{0,0,1},
                        0,0,1,0,0,1,0);
        };
        appendProbe();appendProbe();appendProbe();
        if(!bounded.limitExceeded||bounded.vertices.size()!=3u){
            std::cerr << "FAIL [0] Vulkan mesh builder did not report capacity overflow" << std::endl;
            return 11;
        }
        // V18 provides its own ground. Even very large authored bounds must
        // not create a second legacy grid or consume the vertex budget.
        m3d::Scene authored;
        m3d::Obj bounds{};
        bounds.mn={-5000.f,-3.f,-5000.f}; bounds.mx={5000.f,25.f,5000.f};
        authored.obj.push_back(bounds); authored.finiteGround=true;
        MeshBuilder authoredMesh(3u);
        authoredMesh.tri({0,0,0},{1,0,0},{0,1,0},
                         {0,0,1},{0,0,1},{0,0,1},0,0,1,0,0,1,0);
        authoredMesh.ground(authored);
        if(authoredMesh.limitExceeded || authoredMesh.vertices.size()!=3u ||
           !authoredMesh.transparent.empty()) {
            std::cerr << "FAIL [ground] Authored Vulkan scene generated a legacy grid" << std::endl;
            return 12;
        }
        m3d::Scene legacy;
        legacy.obj.push_back(m3d::Obj{});
        MeshBuilder legacyMesh;
        legacyMesh.ground(legacy);
        if(legacyMesh.limitExceeded || legacyMesh.vertices.size()!=16u*16u*6u) {
            std::cerr << "FAIL [ground] Legacy Vulkan grid changed" << std::endl;
            return 13;
        }
        m3d::Scene scene;
        scene.mat.resize(2);
        scene.mat[1].name = "glass";
        scene.mat[1].transmissionPercent = 65;
        m3d::Obj t{};
        t.kind = m3d::Kind::Triangle;
        t.a = {-1,0,-2}; t.b = {0,1,-2}; t.c = {1,0,-2};
        t.n0 = t.n1 = t.n2 = {0,0,1};
        t.uv0 = {0,0,0}; t.uv1 = {.5f,1,0}; t.uv2 = {1,0,0};
        t.mn = {-1,0,-2}; t.mx = {1,1,-2};
        scene.obj.push_back(t);
        auto glass = t; glass.mat = 1; scene.obj.push_back(glass);
        m3d::Obj bx{}; bx.kind = m3d::Kind::Box;
        bx.mn = {1,0,-3}; bx.mx = {2,2,-2}; scene.obj.push_back(bx);
        m3d::Obj ell{}; ell.kind = m3d::Kind::Ellipse;
        ell.a = {-2,1,-2}; ell.b = {1,1,1};
        ell.mn = {-3,0,-3}; ell.mx = {-1,2,-1}; scene.obj.push_back(ell);
        std::cout << "Input: " << scene.obj.size() << " objects, "
                  << scene.mat.size() << " materials" << std::endl;
        const auto mesh = m3d::vkmesh::build(scene);
        std::cout << "Output: " << mesh.vertices.size() << " opaque vertices, "
                  << mesh.transparent.size() << " transparent triangles" << std::endl;
        if (mesh.vertices.size() < 39 || (mesh.vertices.size() % 3) ||
            mesh.transparent.size() != 1 || mesh.vertices.size() > 12000000u) {
            std::cerr << "FAIL [1] unexpected mesh counts" << std::endl;
            return 1;
        }
        for (size_t i = 0; i < mesh.vertices.size(); ++i) {
            const auto& v = mesh.vertices[i];
            for (float x : v.p) {
                if (!std::isfinite(x)) {
                    std::cerr << "FAIL [2] non-finite vertex position at index " << i << std::endl;
                    return 2;
                }
            }
            if (v.material >= scene.mat.size()) {
                std::cerr << "FAIL [3] invalid material " << v.material
                          << " at index " << i << std::endl;
                return 3;
            }
        }
        if (mesh.transparent.front().v[0].material != 1) {
            std::cerr << "FAIL [4] incorrect transparent material: "
                      << mesh.transparent.front().v[0].material << std::endl;
            return 4;
        }
        std::cout << "PASS Vulkan shared mesh tessellation" << std::endl;
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL [90] mesh test threw exception: " << e.what() << std::endl;
        return 90;
    } catch (...) {
        std::cerr << "FAIL [91] mesh test threw unknown exception" << std::endl;
        return 91;
    }
}
