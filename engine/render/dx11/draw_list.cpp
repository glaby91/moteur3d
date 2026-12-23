#include "draw_list.h"

#include <QImage>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>
#include <tuple>
#include <unordered_map>
#include <utility>

namespace cse::warp::render::dx11 {
using namespace DirectX;

void check(HRESULT hr, const char* operation) {
    if (SUCCEEDED(hr)) return;
    char code[24];
    std::snprintf(code, sizeof(code), " (0x%08lX)", static_cast<unsigned long>(hr));
    throw std::runtime_error(std::string(operation) + code);
}

ComPtr<ID3D11Buffer> buffer(ID3D11Device* device, UINT binding,
                            std::size_t size, const void* data) {
    if (!size || size > std::numeric_limits<UINT>::max())
        throw std::runtime_error("Invalid DX11 buffer size");
    D3D11_BUFFER_DESC desc{};
    desc.ByteWidth = static_cast<UINT>(size);
    desc.Usage = data ? D3D11_USAGE_IMMUTABLE : D3D11_USAGE_DEFAULT;
    desc.BindFlags = binding;
    D3D11_SUBRESOURCE_DATA init{data, 0, 0};
    ComPtr<ID3D11Buffer> result;
    check(device->CreateBuffer(&desc, data ? &init : nullptr, &result), "CreateBuffer");
    return result;
}

namespace {
struct Image {
    ComPtr<ID3D11ShaderResourceView> view;
    bool cutout;
};
Image upload(ID3D11Device* device, ID3D11DeviceContext* context,
             const scene::TextureResource& texture, RenderTelemetry& stats) {
    const auto& bytes = texture.encodedData;
    const QImage original = QImage::fromData(bytes.data(), static_cast<int>(bytes.size()));
    if (original.isNull()) throw std::runtime_error("Cannot decode " + texture.uri);
    const QImage image = original.convertToFormat(QImage::Format_RGBA8888);
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = image.width();
    desc.Height = image.height();
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    desc.SampleDesc.Count = 1;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ComPtr<ID3D11Texture2D> gpu;
    check(device->CreateTexture2D(&desc, nullptr, &gpu), "Create albedo");
    context->UpdateSubresource(gpu.Get(), 0, nullptr, image.constBits(), UINT(image.bytesPerLine()), 0);
    Image result;
    result.cutout = original.hasAlphaChannel();
    check(device->CreateShaderResourceView(gpu.Get(), nullptr, &result.view), "View albedo");
    context->GenerateMips(result.view.Get());
    stats.bytesUploaded += image.sizeInBytes();
    return result;
}

struct MaterialData {
    XMFLOAT4 base;
    XMFLOAT4 emission;
    XMFLOAT4 properties;
};
bool transparent(const scene::MaterialResource& material) {
    return material.transmission >= 0.05f || material.baseColor[3] < 0.999f;
}
} // namespace

DrawList::Placement DrawList::place(const scene::Matrix4& world) {
    XMFLOAT4X4 m;
    for (unsigned i = 0; i < 16; ++i) m.m[i/4][i%4] = float(world.values[i]);
    // Matrix4 is column-major. DirectXMath reads those columns as rows.
    const auto model = XMLoadFloat4x4(&m);
    const auto affine = XMMatrixTranspose(model);
    XMVECTOR determinant;
    const auto normal = XMMatrixInverse(&determinant, model);
    if (!std::isfinite(XMVectorGetX(determinant)) || XMVectorGetX(determinant) == 0)
        throw std::runtime_error("Non-invertible instance matrix");
    Placement result{};
    for (unsigned row = 0; row < 3; ++row) {
        XMStoreFloat4(&result.world[row], affine.r[row]);
        XMStoreFloat4(&result.normal[row], normal.r[row]);
    }
    return result;
}

void DrawList::build(ID3D11Device* device, ID3D11DeviceContext* context,
                     const SceneDrawView& view, RenderTelemetry& stats) {
    if (!view.itemCount || view.itemCount > UINT_MAX / sizeof(Placement))
        throw std::runtime_error("Empty or oversized draw list");
    std::vector<scene::MeshVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::unordered_map<const scene::MeshResource*, Geometry> meshes;
    std::unordered_map<const scene::MaterialResource*, UINT> materials;
    std::unordered_map<std::string, Image> images;

    itemForSlot_.resize(view.itemCount);
    std::iota(itemForSlot_.begin(), itemForSlot_.end(), std::size_t(0));
    std::stable_sort(itemForSlot_.begin(), itemForSlot_.end(), [&](auto i, auto j) {
        const auto& a = view.items[i];
        const auto& b = view.items[j];
        return std::tie(a.materialId, a.meshId) < std::tie(b.materialId, b.meshId);
    });
    placements_.reserve(view.itemCount);
    geometryForSlot_.reserve(view.itemCount);
    for (const auto index : itemForSlot_) {
        const auto& item = view.items[index];
        if (!item.mesh || !item.material) throw std::runtime_error("Unresolved draw item");
        const auto& mesh = *item.mesh;
        const auto& material = *item.material;
        auto [geometry, newMesh] = meshes.try_emplace(item.mesh);
        if (newMesh) {
            if (vertices.size() + mesh.vertices.size() > UINT_MAX / sizeof(scene::MeshVertex) ||
                indices.size() + mesh.indices.size() > UINT_MAX / sizeof(UINT))
                throw std::runtime_error("Geometry exceeds DX11 buffer capacity");
            XMFLOAT3 center{};
            XMFLOAT3 minimum{FLT_MAX, FLT_MAX, FLT_MAX};
            XMFLOAT3 maximum{-FLT_MAX, -FLT_MAX, -FLT_MAX};
            for (const auto& v : mesh.vertices) {
                center.x += v.position[0];
                center.y += v.position[1];
                center.z += v.position[2];
                minimum.x = std::min(minimum.x, v.position[0]);
                minimum.y = std::min(minimum.y, v.position[1]);
                minimum.z = std::min(minimum.z, v.position[2]);
                maximum.x = std::max(maximum.x, v.position[0]);
                maximum.y = std::max(maximum.y, v.position[1]);
                maximum.z = std::max(maximum.z, v.position[2]);
            }
            const float scale = 1.f / float(mesh.vertices.size());
            geometry->second = {UINT(indices.size()), UINT(mesh.indices.size()), INT(vertices.size()),
                                {center.x*scale, center.y*scale, center.z*scale}, minimum, maximum};
            vertices.insert(vertices.end(), mesh.vertices.begin(), mesh.vertices.end());
            indices.insert(indices.end(), mesh.indices.begin(), mesh.indices.end());
        }
        auto [surface, newMaterial] = materials.try_emplace(item.material, UINT(surfaces_.size()));
        if (newMaterial) {
            Surface entry;
            if (!material.baseColorTexture.empty()) {
                const auto* texture = view.resources->texture(material.baseColorTexture);
                if (!texture) throw std::runtime_error("Missing albedo for " + material.id);
                auto [it, fresh] = images.try_emplace(texture->uri);
                if (fresh) it->second = upload(device, context, *texture, stats);
                entry.image = it->second.view;
                entry.cutout = it->second.cutout;
            }
            const auto& b = material.baseColor;
            const auto& e = material.emissionColor;
            const MaterialData data{{b[0]*b[0], b[1]*b[1], b[2]*b[2], b[3]},
                                    {e[0], e[1], e[2], material.emissionIntensity},
                                    {material.metallic, material.roughness, material.transmission,
                                     entry.image ? 1.f : 0.f}};
            entry.constants = buffer(device, D3D11_BIND_CONSTANT_BUFFER, sizeof(data), &data);
            stats.bytesUploaded += sizeof(data);
            surfaces_.push_back(std::move(entry));
        }
        Batch batch{geometry->second, surface->second, UINT(placements_.size()), 1};
        placements_.push_back(place(item.worldTransform));
        geometryForSlot_.push_back(geometry->second);
        if (transparent(material)) {
            glass_.push_back({batch});
        } else if (!opaque_.empty() && opaque_.back().material == batch.material &&
                   opaque_.back().geometry.firstIndex == batch.geometry.firstIndex) {
            ++opaque_.back().count;
        } else {
            opaque_.push_back(batch);
        }
    }
    const auto vertexBytes = vertices.size()*sizeof(scene::MeshVertex);
    const auto indexBytes = indices.size()*sizeof(UINT);
    const auto placementBytes = placements_.size()*sizeof(Placement);
    vertices_ = buffer(device, D3D11_BIND_VERTEX_BUFFER, vertexBytes, vertices.data());
    indices_ = buffer(device, D3D11_BIND_INDEX_BUFFER, indexBytes, indices.data());
    instances_ = buffer(device, D3D11_BIND_VERTEX_BUFFER, placementBytes);
    glassInstances_ = buffer(device, D3D11_BIND_VERTEX_BUFFER, placementBytes);
    shadowInstances_ = buffer(device, D3D11_BIND_VERTEX_BUFFER, placementBytes);
    context->UpdateSubresource(instances_.Get(), 0, nullptr, placements_.data(), 0, 0);
    context->UpdateSubresource(glassInstances_.Get(), 0, nullptr, placements_.data(), 0, 0);
    context->UpdateSubresource(shadowInstances_.Get(), 0, nullptr, placements_.data(), 0, 0);
    stats.bytesUploaded += vertexBytes + indexBytes + placementBytes;
    source_ = view;
}

bool DrawList::sync(ID3D11Device* device, ID3D11DeviceContext* context,
                    const SceneDrawView& view, RenderTelemetry& stats) {
    if (source_.owner != view.owner || source_.resources != view.resources ||
        source_.items != view.items || source_.itemCount != view.itemCount ||
        view.transformRevision < source_.transformRevision) {
        DrawList next;
        next.build(device, context, view, stats);
        *this = std::move(next);
        return true;
    }
    if (view.transformRevision == source_.transformRevision) return false;

    // Neighboring changed placements share one transfer. No vertex or index data moves.
    const auto changed = [&](std::size_t slot) {
        return view.items[itemForSlot_[slot]].transformRevision > source_.transformRevision;
    };
    for (std::size_t i = 0; i < placements_.size();) {
        if (!changed(i)) { ++i; continue; }
        const auto first = i;
        do {
            placements_[i] = place(view.items[itemForSlot_[i]].worldTransform);
            ++i;
        } while (i < placements_.size() && changed(i));
        const D3D11_BOX range{UINT(first*sizeof(Placement)), 0, 0, UINT(i*sizeof(Placement)), 1, 1};
        context->UpdateSubresource(instances_.Get(), 0, &range, placements_.data()+first, 0, 0);
        context->UpdateSubresource(glassInstances_.Get(), 0, &range, placements_.data()+first, 0, 0);
        context->UpdateSubresource(shadowInstances_.Get(), 0, &range, placements_.data()+first, 0, 0);
        stats.bytesUploaded += range.right - range.left;
    }
    source_ = view;
    return true;
}

void DrawList::draw(ID3D11DeviceContext* context, const CameraView& camera,
                    bool glass, bool shadow, const XMFLOAT4X4& viewProjection,
                    bool enableCulling,
                    ID3D11PixelShader* pixelShader,
                    RenderTelemetry& stats) {
    static_assert(sizeof(scene::MeshVertex) == 32 && sizeof(Placement) == 96);
    ID3D11Buffer* instanceBuffer = shadow ? shadowInstances_.Get() :
        (glass ? glassInstances_.Get() : instances_.Get());
    ID3D11Buffer* buffers[] = {vertices_.Get(), instanceBuffer};
    constexpr UINT strides[] = {sizeof(scene::MeshVertex), sizeof(Placement)};
    constexpr UINT offsets[] = {0, 0};
    context->IASetVertexBuffers(0, 2, buffers, strides, offsets);
    context->IASetIndexBuffer(indices_.Get(), DXGI_FORMAT_R32_UINT, 0);
    UINT bound = UINT_MAX;
    auto submit = [&](const Batch& batch) {
        if (bound != batch.material) {
            bound = batch.material;
            const auto& surface = surfaces_[bound];
            context->PSSetShader(shadow && !surface.cutout ? nullptr : pixelShader, nullptr, 0);
            context->PSSetConstantBuffers(1, 1, surface.constants.GetAddressOf());
            context->PSSetShaderResources(0, 1, surface.image.GetAddressOf());
        }
        const auto& g = batch.geometry;
        context->DrawIndexedInstanced(g.indexCount, batch.count, g.firstIndex, g.baseVertex, batch.first);
        ++stats.drawCalls;
        stats.trianglesSubmitted += std::uint64_t(g.indexCount/3) * batch.count;
    };
    // The shadow stream stays in the source slot order. Preserve the original
    // batch indices; camera-space compaction is only valid for color passes.
    if (shadow) {
        for (const auto& batch : opaque_) submit(batch);
        return;
    }
    // Keep the established submission path when visibility is disabled. The
    // frustum experiment must not reorder or rewrite the live instance stream.
    if (!enableCulling && !shadow) {
        if (!glass) {
            for (const auto& batch : opaque_) submit(batch);
            return;
        }
        const auto& eye = camera.position;
        const auto& at = camera.target;
        for (auto& entry : glass_) {
            const auto& p = entry.batch.geometry.center;
            const auto* r = placements_[entry.batch.first].world;
            auto coord = [&](unsigned i) {
                return r[i].x*p.x + r[i].y*p.y + r[i].z*p.z + r[i].w;
            };
            entry.depth = float(coord(0)*(at.x-eye.x) + coord(1)*(at.y-eye.y) +
                                coord(2)*(at.z-eye.z));
        }
        std::sort(glass_.begin(), glass_.end(), [](const auto& a, const auto& b) {
            return a.depth == b.depth ? a.batch.first < b.batch.first : a.depth > b.depth;
        });
        for (const auto& entry : glass_) submit(entry.batch);
        return;
    }
    // Build one conservative world-space box per object. A visible object
    // keeps every mesh part, even when only a small portion crosses the view.
    const auto vp = XMLoadFloat4x4(&viewProjection);
    struct Bounds {
        XMFLOAT3 minimum{FLT_MAX, FLT_MAX, FLT_MAX};
        XMFLOAT3 maximum{-FLT_MAX, -FLT_MAX, -FLT_MAX};
    };
    std::unordered_map<std::string, Bounds> objectBounds;
    objectBounds.reserve(source_.itemCount);
    for (std::size_t slot = 0; slot < itemForSlot_.size(); ++slot) {
        const auto& item = source_.items[itemForSlot_[slot]];
        auto& bounds = objectBounds[item.instanceId];
        const auto& g = geometryForSlot_[slot];
        const auto& p = placements_[slot];
        // Placement rows are consumed as row vectors in HLSL via dot(row,p).
        // Transpose here so DirectXMath's row-vector transform produces the
        // exact same world point as the vertex shader.
        const auto world = XMMatrixTranspose(XMMatrixSet(
            p.world[0].x,p.world[0].y,p.world[0].z,p.world[0].w,
            p.world[1].x,p.world[1].y,p.world[1].z,p.world[1].w,
            p.world[2].x,p.world[2].y,p.world[2].z,p.world[2].w,
            0,0,0,1));
        for (unsigned corner=0; corner<8; ++corner) {
            const auto local=XMVectorSet(corner&1 ? g.maximum.x:g.minimum.x,
                                         corner&2 ? g.maximum.y:g.minimum.y,
                                         corner&4 ? g.maximum.z:g.minimum.z,1);
            XMFLOAT3 point;
            XMStoreFloat3(&point, XMVector3TransformCoord(local, world));
            bounds.minimum.x = std::min(bounds.minimum.x, point.x);
            bounds.minimum.y = std::min(bounds.minimum.y, point.y);
            bounds.minimum.z = std::min(bounds.minimum.z, point.z);
            bounds.maximum.x = std::max(bounds.maximum.x, point.x);
            bounds.maximum.y = std::max(bounds.maximum.y, point.y);
            bounds.maximum.z = std::max(bounds.maximum.z, point.z);
        }
    }
    std::unordered_map<std::string, bool> objectVisible;
    objectVisible.reserve(objectBounds.size());
    for (const auto& [id, bounds] : objectBounds) {
        bool outsideLeft=true, outsideRight=true, outsideBottom=true, outsideTop=true;
        for (unsigned corner=0; corner<8; ++corner) {
            const auto world=XMVectorSet(corner&1 ? bounds.maximum.x:bounds.minimum.x,
                                         corner&2 ? bounds.maximum.y:bounds.minimum.y,
                                         corner&4 ? bounds.maximum.z:bounds.minimum.z,1);
            XMFLOAT4 clip;
            XMStoreFloat4(&clip, XMVector4Transform(world, vp));
            outsideLeft   &= clip.x < -clip.w;
            outsideRight  &= clip.x >  clip.w;
            outsideBottom &= clip.y < -clip.w;
            outsideTop    &= clip.y >  clip.w;
        }
        // Leave near/far clipping to DX11 for boxes crossing the eye plane.
        objectVisible.emplace(id, !(outsideLeft || outsideRight || outsideBottom || outsideTop));
    }

    // Compact visible instance transforms once per pass so each existing
    // material/mesh batch stays a single draw call.
    std::vector<Placement> visiblePlacements;
    std::vector<Batch> visibleBatches;
    visiblePlacements.reserve(placements_.size());
    auto append = [&](const Batch& source) {
        const auto first=UINT(visiblePlacements.size());
        std::uint64_t skipped=0;
        for (UINT n=0;n<source.count;++n) {
            const auto slot=source.first+n;
            const auto& item = source_.items[itemForSlot_[slot]];
            if (shadow || !enableCulling || objectVisible.at(item.instanceId))
                visiblePlacements.push_back(placements_[slot]);
            else ++skipped;
        }
        if (shadow) skipped=0;
        stats.trianglesSkipped += std::uint64_t(source.geometry.indexCount/3)*skipped;
        if (visiblePlacements.size()!=first)
            visibleBatches.push_back({source.geometry,source.material,first,
                                      UINT(visiblePlacements.size())-first});
    };
    if (!glass) {
        for (const auto& batch:opaque_) append(batch);
        if (!shadow && !visiblePlacements.empty()) {
            const D3D11_BOX range{0,0,0,UINT(visiblePlacements.size()*sizeof(Placement)),1,1};
            context->UpdateSubresource(instances_.Get(),0,&range,visiblePlacements.data(),0,0);
        }
        for (const auto& batch:visibleBatches) submit(batch);
        return;
    }
    const auto& eye = camera.position;
    const auto& at = camera.target;
    for (auto& entry : glass_) {
        const auto& batch = entry.batch;
        const auto& p = batch.geometry.center;
        const auto* r = placements_[batch.first].world;
        auto coord = [&](unsigned i) {
            return r[i].x*p.x + r[i].y*p.y + r[i].z*p.z + r[i].w;
        };
        entry.depth = float(coord(0)*(at.x-eye.x) + coord(1)*(at.y-eye.y) + coord(2)*(at.z-eye.z));
    }
    std::sort(glass_.begin(), glass_.end(), [](const auto& a, const auto& b) {
        if (a.depth == b.depth) return a.batch.first < b.batch.first;
        return a.depth > b.depth;
    });
    for (const auto& entry:glass_) append(entry.batch);
    if (!visiblePlacements.empty()) {
        const D3D11_BOX range{0,0,0,UINT(visiblePlacements.size()*sizeof(Placement)),1,1};
        context->UpdateSubresource(glassInstances_.Get(),0,&range,visiblePlacements.data(),0,0);
    }
    for (const auto& batch:visibleBatches) submit(batch);
}

} // namespace cse::warp::render::dx11
