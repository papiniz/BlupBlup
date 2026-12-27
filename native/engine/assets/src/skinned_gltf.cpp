#include "av/assets/scene.hpp"

#include "av/assets/image.hpp"
#include "av/core/glb.hpp"
#include "av/core/path_text.hpp"

#include <fastgltf/core.hpp>
#include <fastgltf/tools.hpp>
#include <meshoptimizer.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <map>
#include <numeric>
#include <span>
#include <stdexcept>
#include <vector>

namespace av::assets {
namespace {

namespace fg = fastgltf;
using Bytes = std::span<const std::byte>;

void check(fg::Error error)
{
    if (error != fg::Error::None) {
        throw std::runtime_error(std::string(fg::getErrorMessage(error)));
    }
}

fg::Parser make_parser()
{
    return fg::Parser(fg::Extensions::EXT_meshopt_compression |
                      fg::Extensions::KHR_mesh_quantization |
                      fg::Extensions::KHR_texture_basisu |
                      fg::Extensions::EXT_texture_webp |
                      fg::Extensions::KHR_texture_transform);
}

fg::Asset parse_glb(const std::filesystem::path& path)
{
    auto input = fg::GltfDataBuffer::FromPath(path);
    check(input.error());
    auto parser = make_parser();
    auto parsed = parser.loadGltfBinary(input.get(), path.parent_path());
    if (parsed.error() == fg::Error::None) {
        return std::move(parsed.get());
    }
    if (const auto repaired = ::av::glb_without_null_bounds(::av::read_bytes(path))) {
        auto retry_input = fg::GltfDataBuffer::FromBytes(repaired->data(), repaired->size());
        check(retry_input.error());
        auto retry_parser = make_parser();
        auto retried = retry_parser.loadGltfBinary(retry_input.get(), path.parent_path());
        check(retried.error());
        return std::move(retried.get());
    }
    check(parsed.error());
    throw std::runtime_error("unreachable");
}

Bytes slice(Bytes bytes, std::size_t offset, std::size_t length)
{
    if (offset > bytes.size() || length > bytes.size() - offset) {
        throw std::runtime_error("GLB buffer slice out of range");
    }
    return bytes.subspan(offset, length);
}

Bytes buffer_bytes(const fg::Asset& asset, std::size_t index)
{
    return std::visit([](const auto& source) -> Bytes {
        if constexpr (requires { source.bytes; }) {
            return Bytes(source.bytes.data(), source.bytes.size());
        } else {
            throw std::runtime_error("expected an embedded GLB buffer");
        }
    }, asset.buffers.at(index).data);
}

struct Views {
    explicit Views(const fg::Asset& asset) : decoded(asset.bufferViews.size())
    {
        for (std::size_t i = 0; i < decoded.size(); ++i) {
            const auto& view = asset.bufferViews[i];
            if (view.meshoptCompression) {
                const auto& info = *view.meshoptCompression;
                const auto stride = info.byteStride;
                const auto input = slice(buffer_bytes(asset, info.bufferIndex), info.byteOffset, info.byteLength);
                const auto* raw = reinterpret_cast<const unsigned char*>(input.data());
                std::vector<std::byte> out(view.byteLength);
                int status = -1;
                if (info.mode == fg::MeshoptCompressionMode::Attributes)
                    status = meshopt_decodeVertexBuffer(out.data(), info.count, stride, raw, input.size());
                else if (info.mode == fg::MeshoptCompressionMode::Triangles)
                    status = meshopt_decodeIndexBuffer(out.data(), info.count, stride, raw, input.size());
                else if (info.mode == fg::MeshoptCompressionMode::Indices)
                    status = meshopt_decodeIndexSequence(out.data(), info.count, stride, raw, input.size());
                if (status != 0) throw std::runtime_error("meshopt decode failed");
                if (info.filter == fg::MeshoptCompressionFilter::Octahedral)
                    meshopt_decodeFilterOct(out.data(), info.count, stride);
                else if (info.filter == fg::MeshoptCompressionFilter::Quaternion)
                    meshopt_decodeFilterQuat(out.data(), info.count, stride);
                else if (info.filter == fg::MeshoptCompressionFilter::Exponential)
                    meshopt_decodeFilterExp(out.data(), info.count, stride);
                decoded[i] = std::move(out);
            }
        }
    }

    Bytes operator()(const fg::Asset& asset, std::size_t index) const
    {
        const auto& view = asset.bufferViews.at(index);
        if (view.meshoptCompression) return Bytes(decoded[index].data(), decoded[index].size());
        return slice(buffer_bytes(asset, view.bufferIndex), view.byteOffset, view.byteLength);
    }

    std::vector<std::vector<std::byte>> decoded;
};

template <std::size_t N, typename V>
std::array<float, N> to_array(const V& source)
{
    std::array<float, N> result{};
    for (std::size_t i = 0; i < N; ++i) result[i] = static_cast<float>(source[i]);
    return result;
}

std::array<float, 16> matrix_cols(const fg::math::fmat4x4& value)
{
    std::array<float, 16> out{};
    for (std::size_t col = 0; col < 4; ++col) {
        for (std::size_t row = 0; row < 4; ++row) {
            out[col * 4 + row] = value[col][row];
        }
    }
    return out;
}

std::array<float, 3> xform_pos(const fg::math::fmat4x4& m, const std::array<float, 3>& p)
{
    return {
        m[0][0] * p[0] + m[1][0] * p[1] + m[2][0] * p[2] + m[3][0],
        m[0][1] * p[0] + m[1][1] * p[1] + m[2][1] * p[2] + m[3][1],
        m[0][2] * p[0] + m[1][2] * p[1] + m[2][2] * p[2] + m[3][2],
    };
}

std::array<float, 3> xform_dir(const fg::math::fmat4x4& m, const std::array<float, 3>& v)
{
    return {
        m[0][0] * v[0] + m[1][0] * v[1] + m[2][0] * v[2],
        m[0][1] * v[0] + m[1][1] * v[1] + m[2][1] * v[2],
        m[0][2] * v[0] + m[1][2] * v[1] + m[2][2] * v[2],
    };
}

class ImageLoader {
public:
    ImageLoader(SkinnedMesh& out, const fg::Asset& asset, const Views& views)
        : out_(out), asset_(asset), views_(views)
    {
    }

    TextureSlot slot(const fg::TextureInfo& info, ImageUsage usage)
    {
        const auto& source = asset_.textures.at(info.textureIndex);
        const auto image = source.basisuImageIndex ? source.basisuImageIndex
                         : source.webpImageIndex ? source.webpImageIndex : source.imageIndex;
        if (!image) throw std::runtime_error("GLB texture has no supported image");
        const auto [entry, inserted] = indices_.try_emplace(
            std::pair{*image, usage}, static_cast<std::uint32_t>(out_.textures.size()));
        if (inserted) {
            out_.textures.push_back(load(*image, usage));
        }
        TextureSlot result;
        result.texture = entry->second;
        result.uv_set = static_cast<std::uint32_t>(info.texCoordIndex);
        if (const auto& t = info.transform) {
            result.uv_set = static_cast<std::uint32_t>(t->texCoordIndex.value_or(info.texCoordIndex));
            result.offset = to_array<2>(t->uvOffset);
            result.scale = to_array<2>(t->uvScale);
            result.rotation = t->rotation;
        }
        return result;
    }

private:
    Texture load(std::size_t index, ImageUsage usage) const
    {
        const auto& image = asset_.images.at(index);
        return std::visit([&](const auto& source) -> Texture {
            using T = std::remove_cvref_t<decltype(source)>;
            Bytes bytes;
            fg::MimeType mime;
            if constexpr (std::is_same_v<T, fg::sources::BufferView>) {
                bytes = views_(asset_, source.bufferViewIndex);
                mime = source.mimeType;
            } else if constexpr (requires { source.bytes; }) {
                bytes = Bytes(source.bytes.data(), source.bytes.size());
                mime = source.mimeType;
            } else {
                throw std::runtime_error("expected an embedded GLB image");
            }
            const std::span data(bytes.data(), bytes.size());
            switch (mime) {
            case fg::MimeType::KTX2: return decode_ktx2(data, usage);
            case fg::MimeType::PNG: return decode_image(data, "image/png", usage);
            case fg::MimeType::JPEG: return decode_image(data, "image/jpeg", usage);
            case fg::MimeType::WEBP: return decode_image(data, "image/webp", usage);
            default: return decode_image(data, "embedded image", usage);
            }
        }, image.data);
    }

    SkinnedMesh& out_;
    const fg::Asset& asset_;
    const Views& views_;
    std::map<std::pair<std::size_t, ImageUsage>, std::uint32_t> indices_;
};

} // namespace

SkinnedMesh load_skinned_glb(const std::filesystem::path& path)
try {
    const auto asset = parse_glb(path);
    const Views views(asset);
    SkinnedMesh result;
    result.joints.resize(asset.nodes.size());

    std::vector<fg::math::fmat4x4> node_worlds(asset.nodes.size(), fg::math::fmat4x4(1.f));
    std::vector<std::pair<std::size_t, fg::math::fmat4x4>> pending;
    std::vector<bool> has_parent(asset.nodes.size(), false);
    for (std::size_t i = 0; i < asset.nodes.size(); ++i) {
        result.joints[i].name = std::string(asset.nodes[i].name);
        for (const auto child : asset.nodes[i].children) {
            result.joints.at(child).parent = static_cast<int>(i);
            has_parent.at(child) = true;
        }
    }
    if (asset.scenes.empty()) {
        for (std::size_t i = 0; i < asset.nodes.size(); ++i) {
            if (!has_parent[i]) pending.emplace_back(i, fg::math::fmat4x4(1.f));
        }
    } else {
        for (const auto root : asset.scenes.at(asset.defaultScene.value_or(0)).nodeIndices) {
            pending.emplace_back(root, fg::math::fmat4x4(1.f));
        }
    }
    while (!pending.empty()) {
        const auto [idx, parent_m] = pending.back();
        pending.pop_back();
        const auto world = fg::getTransformMatrix(asset.nodes[idx], parent_m);
        node_worlds[idx] = world;
        result.joints[idx].world = matrix_cols(world);
        for (const auto child : asset.nodes[idx].children) {
            pending.emplace_back(child, world);
        }
    }

    ImageLoader images(result, asset, views);
    result.materials.reserve(asset.materials.size());
    for (const auto& mat : asset.materials) {
        Material m;
        m.name = std::string(mat.name);
        m.base_color = to_array<4>(mat.pbrData.baseColorFactor);
        m.metallic = mat.pbrData.metallicFactor;
        m.roughness = mat.pbrData.roughnessFactor;
        m.double_sided = mat.doubleSided;
        m.alpha_cutoff = mat.alphaCutoff;
        m.alpha_mode = mat.alphaMode == fg::AlphaMode::Mask ? AlphaMode::mask
                     : mat.alphaMode == fg::AlphaMode::Blend ? AlphaMode::blend : AlphaMode::opaque;
        if (mat.pbrData.baseColorTexture)
            m.base_color_texture = images.slot(*mat.pbrData.baseColorTexture, ImageUsage::color);
        if (mat.normalTexture) {
            m.normal_texture = images.slot(*mat.normalTexture, ImageUsage::normal);
            m.normal_scale = mat.normalTexture->scale;
        }
        if (mat.pbrData.metallicRoughnessTexture)
            m.metallic_roughness_texture = images.slot(*mat.pbrData.metallicRoughnessTexture, ImageUsage::linear);
        result.materials.push_back(std::move(m));
    }

    for (std::size_t node_idx = 0; node_idx < asset.nodes.size(); ++node_idx) {
        const auto& node = asset.nodes[node_idx];
        if (!node.meshIndex) continue;
        const auto& mesh = asset.meshes.at(*node.meshIndex);

        std::vector<std::uint16_t> skin_node_map;
        std::vector<fg::math::fmat4x4> skin_bind_worlds;
        if (node.skinIndex) {
            const auto& skin = asset.skins.at(*node.skinIndex);
            skin_node_map.resize(skin.joints.size());
            skin_bind_worlds.resize(skin.joints.size(), fg::math::fmat4x4(1.f));
            std::vector<fg::math::fmat4x4> ibms(skin.joints.size(), fg::math::fmat4x4(1.f));
            if (skin.inverseBindMatrices) {
                const auto& ibm_acc = asset.accessors.at(*skin.inverseBindMatrices);
                fg::iterateAccessorWithIndex<fg::math::fmat4x4>(
                    asset, ibm_acc, [&](const fg::math::fmat4x4& mat, std::size_t k) {
                        if (k < ibms.size()) ibms[k] = mat;
                    }, views);
            }
            for (std::size_t j = 0; j < skin.joints.size(); ++j) {
                const auto joint_node = skin.joints[j];
                skin_node_map[j] = static_cast<std::uint16_t>(joint_node);
                skin_bind_worlds[j] = node_worlds.at(joint_node) * ibms[j];
            }
        }

        for (const auto& prim : mesh.primitives) {
            if (prim.type != fg::PrimitiveType::Triangles) continue;
            const auto pos_it = prim.findAttribute("POSITION");
            if (pos_it == prim.attributes.end()) continue;
            const auto& pos_acc = asset.accessors.at(pos_it->accessorIndex);
            const std::size_t vcount = pos_acc.count;
            if (!vcount) continue;

            const auto base_vertex = static_cast<std::uint32_t>(result.vertices.size());
            std::vector<SkinnedVertex> verts(vcount);
            const std::uint32_t mat_idx = prim.materialIndex ? static_cast<std::uint32_t>(*prim.materialIndex) : no_index;
            for (auto& v : verts) {
                v.material = mat_idx;
                v.normal = {0.f, 1.f, 0.f};
            }

            fg::iterateAccessorWithIndex<fg::math::fvec3>(
                asset, pos_acc, [&](const fg::math::fvec3& p, std::size_t i) {
                    verts[i].position = to_array<3>(p);
                }, views);

            if (const auto n_it = prim.findAttribute("NORMAL"); n_it != prim.attributes.end()) {
                fg::iterateAccessorWithIndex<fg::math::fvec3>(
                    asset, asset.accessors.at(n_it->accessorIndex),
                    [&](const fg::math::fvec3& n, std::size_t i) {
                        verts[i].normal = to_array<3>(n);
                    }, views);
            }
            if (const auto uv_it = prim.findAttribute("TEXCOORD_0"); uv_it != prim.attributes.end()) {
                fg::iterateAccessorWithIndex<fg::math::fvec2>(
                    asset, asset.accessors.at(uv_it->accessorIndex),
                    [&](const fg::math::fvec2& uv, std::size_t i) {
                        verts[i].uv = to_array<2>(uv);
                    }, views);
            }

            if (!skin_node_map.empty()) {
                if (const auto j_it = prim.findAttribute("JOINTS_0"); j_it != prim.attributes.end()) {
                    fg::iterateAccessorWithIndex<fg::math::u16vec4>(
                        asset, asset.accessors.at(j_it->accessorIndex),
                        [&](const fg::math::u16vec4& j, std::size_t i) {
                            for (std::size_t k = 0; k < 4; ++k) {
                                verts[i].joints[k] = j[k];
                            }
                        }, views);
                }
                if (const auto w_it = prim.findAttribute("WEIGHTS_0"); w_it != prim.attributes.end()) {
                    fg::iterateAccessorWithIndex<fg::math::fvec4>(
                        asset, asset.accessors.at(w_it->accessorIndex),
                        [&](const fg::math::fvec4& w, std::size_t i) {
                            verts[i].weights = to_array<4>(w);
                        }, views);
                }
                for (auto& v : verts) {
                    float sum = v.weights[0] + v.weights[1] + v.weights[2] + v.weights[3];
                    if (sum <= 1e-6f) {
                        v.weights = {1.f, 0.f, 0.f, 0.f};
                        sum = 1.f;
                    }
                    std::array<float, 3> world_p{};
                    std::array<float, 3> world_n{};
                    for (std::size_t k = 0; k < 4; ++k) {
                        const float wk = v.weights[k] / sum;
                        v.weights[k] = wk;
                        const auto raw_j = std::min<std::size_t>(v.joints[k], skin_node_map.size() - 1);
                        v.joints[k] = skin_node_map[raw_j];
                        if (wk > 0.f) {
                            const auto wp = xform_pos(skin_bind_worlds[raw_j], v.position);
                            const auto wn = xform_dir(skin_bind_worlds[raw_j], v.normal);
                            for (int a = 0; a < 3; ++a) {
                                world_p[a] += wk * wp[a];
                                world_n[a] += wk * wn[a];
                            }
                        }
                    }
                    v.position = world_p;
                    const float nlen = std::sqrt(world_n[0]*world_n[0] + world_n[1]*world_n[1] + world_n[2]*world_n[2]);
                    if (nlen > 1e-6f) v.normal = {world_n[0]/nlen, world_n[1]/nlen, world_n[2]/nlen};
                }
            } else {
                const auto& world = node_worlds[node_idx];
                const auto joint_id = static_cast<std::uint16_t>(node_idx);
                for (auto& v : verts) {
                    v.position = xform_pos(world, v.position);
                    auto wn = xform_dir(world, v.normal);
                    const float nlen = std::sqrt(wn[0]*wn[0] + wn[1]*wn[1] + wn[2]*wn[2]);
                    if (nlen > 1e-6f) wn = {wn[0]/nlen, wn[1]/nlen, wn[2]/nlen};
                    v.normal = wn;
                    v.joints = {joint_id, 0, 0, 0};
                    v.weights = {1.f, 0.f, 0.f, 0.f};
                }
            }

            result.vertices.insert(result.vertices.end(), verts.begin(), verts.end());
            if (prim.indicesAccessor) {
                const auto& i_acc = asset.accessors.at(*prim.indicesAccessor);
                result.indices.reserve(result.indices.size() + i_acc.count);
                fg::iterateAccessor<std::uint32_t>(
                    asset, i_acc, [&](std::uint32_t idx) {
                        result.indices.push_back(base_vertex + std::min<std::uint32_t>(idx, static_cast<std::uint32_t>(vcount - 1)));
                    }, views);
            } else {
                result.indices.reserve(result.indices.size() + vcount);
                for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(vcount); ++i) {
                    result.indices.push_back(base_vertex + i);
                }
            }
        }
    }

    return result;
} catch (const std::exception& error) {
    throw std::runtime_error(av::path_text(path) + ": " + error.what());
}

} // namespace av::assets
