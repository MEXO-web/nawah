#include "Model.h"

#include <map>
#include <set>
#include <tuple>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <unordered_map>

namespace nawah {

namespace {

// A node's local matrix as translation, rotation and scale. glTF writes a node
// as T * R * S (or as a matrix that means the same), so the decomposition is
// exact: the columns are the axes, their lengths are the scale, and what is left
// is a rotation. The clip has to be written back in the same three parts,
// because a keyframe animates one of them and leaves the others alone.
void Decompose(const Mat4& m, Vec3* t, Vec4* r, Vec3* s) {
    t->x = m.m[12]; t->y = m.m[13]; t->z = m.m[14];
    Vec3 ax(m.m[0], m.m[1], m.m[2]);
    Vec3 ay(m.m[4], m.m[5], m.m[6]);
    Vec3 az(m.m[8], m.m[9], m.m[10]);
    s->x = Length(ax); s->y = Length(ay); s->z = Length(az);
    if (s->x > 0.0f) ax = ax / s->x;
    if (s->y > 0.0f) ay = ay / s->y;
    if (s->z > 0.0f) az = az / s->z;

    const float trace = ax.x + ay.y + az.z;
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
    if (trace > 0.0f) {
        const float k = std::sqrt(trace + 1.0f) * 2.0f;
        w = 0.25f * k;
        x = (ay.z - az.y) / k;
        y = (az.x - ax.z) / k;
        z = (ax.y - ay.x) / k;
    } else if (ax.x > ay.y && ax.x > az.z) {
        const float k = std::sqrt(1.0f + ax.x - ay.y - az.z) * 2.0f;
        w = (ay.z - az.y) / k;
        x = 0.25f * k;
        y = (ay.x + ax.y) / k;
        z = (az.x + ax.z) / k;
    } else if (ay.y > az.z) {
        const float k = std::sqrt(1.0f + ay.y - ax.x - az.z) * 2.0f;
        w = (az.x - ax.z) / k;
        x = (ay.x + ax.y) / k;
        y = 0.25f * k;
        z = (az.y + ay.z) / k;
    } else {
        const float k = std::sqrt(1.0f + az.z - ax.x - ay.y) * 2.0f;
        w = (ax.y - ay.x) / k;
        x = (az.x + ax.z) / k;
        y = (az.y + ay.z) / k;
        z = 0.25f * k;
    }
    r->x = x; r->y = y; r->z = z; r->w = w;
}

// One sampler at one time. STEP holds the previous key; CUBICSPLINE stores three
// values per key (in-tangent, value, out-tangent) and is read here as its value
// key, which is what the curve passes through.
int SampleFloatCount(const AnimationSampler& sampler) {
    return sampler.interpolation == 2 ? sampler.components * 3 : sampler.components;
}

const float* SampleAt(const AnimationSampler& sampler, float time, float* scratch, int components) {
    const int keyCount = static_cast<int>(sampler.times.size());
    if (keyCount == 0) return nullptr;
    const int stride = SampleFloatCount(sampler);
    auto valueAt = [&](int key, int component) -> float {
        const int offset = key * stride + (sampler.interpolation == 2 ? components : 0);
        const size_t index = static_cast<size_t>(offset + component);
        return index < sampler.values.size() ? sampler.values[index] : 0.0f;
    };
    if (keyCount == 1 || time <= sampler.times[0]) {
        for (int c = 0; c < components; ++c) scratch[c] = valueAt(0, c);
        return scratch;
    }
    if (time >= sampler.times[static_cast<size_t>(keyCount - 1)]) {
        for (int c = 0; c < components; ++c) scratch[c] = valueAt(keyCount - 1, c);
        return scratch;
    }
    int key = 0;
    while (key + 1 < keyCount && sampler.times[static_cast<size_t>(key + 1)] <= time) ++key;
    const float t0 = sampler.times[static_cast<size_t>(key)];
    const float t1 = sampler.times[static_cast<size_t>(key + 1)];
    const float span = t1 - t0;
    float t = span > 0.0f ? (time - t0) / span : 0.0f;
    if (sampler.interpolation == 1) t = 0.0f;                 // STEP: hold this key
    for (int c = 0; c < components; ++c) {
        const float a = valueAt(key, c);
        const float b = valueAt(key + 1, c);
        scratch[c] = a + (b - a) * t;
    }
    return scratch;
}

} // namespace

namespace {

// A vertex set the engine owns, packed the way VertexBuffer wants it. Used by
// the decimator, which cannot hand the GPU pointers into the file any more.
struct PackedMesh {
    std::vector<float> positions;
    std::vector<float> normals;
    std::vector<float> uvs;
    std::vector<unsigned int> indices;
    VertexSet set;
    IndexSet indexSet;

    void PointSetAtArrays() {
        set.position.data = reinterpret_cast<const unsigned char*>(positions.data());
        set.position.count = static_cast<int>(positions.size() / 3);
        set.position.stride = static_cast<int>(sizeof(float) * 3);
        set.normal.data = normals.empty() ? nullptr : reinterpret_cast<const unsigned char*>(normals.data());
        set.normal.count = static_cast<int>(normals.size() / 3);
        set.normal.stride = static_cast<int>(sizeof(float) * 3);
        set.uv.data = uvs.empty() ? nullptr : reinterpret_cast<const unsigned char*>(uvs.data());
        set.uv.count = static_cast<int>(uvs.size() / 2);
        set.uv.stride = static_cast<int>(sizeof(float) * 2);
        set.hasUv = !uvs.empty();
        set.hasUv1 = false;
        indexSet.data = reinterpret_cast<const unsigned char*>(indices.data());
        indexSet.count = static_cast<int>(indices.size());
        indexSet.componentType = GL_UNSIGNED_INT;
    }
};

int IndexAt(const IndexSet* indices, int i) {
    if (indices == nullptr) return i;
    if (indices->componentType == GL_UNSIGNED_INT) return static_cast<int>(reinterpret_cast<const unsigned int*>(indices->data)[i]);
    if (indices->componentType == GL_UNSIGNED_SHORT) return static_cast<int>(reinterpret_cast<const unsigned short*>(indices->data)[i]);
    return static_cast<int>(indices->data[i]);
}

// Vertex clustering: snap every vertex to a cell of a grid laid over the mesh,
// average what lands in each cell, and rebuild the triangles from the averaged
// vertices. Degenerate triangles fall out on their own. It is the cheapest
// decimation that works on any mesh, including the ones in this library that
// arrived with no clean edge flow to collapse.
namespace {
// Below this a primitive is too sparse for clustering to do anything but
// damage: the grid ends up larger than the detail it is meant to keep.
constexpr int kMinTrianglesForLod = 4000;
}  // namespace

bool Decimate(const VertexSet& set, const IndexSet* indices, PackedMesh* out) {
    const int vertexCount = set.position.count;
    const int indexCount = indices != nullptr ? indices->count : vertexCount;
    if (vertexCount < 6 || indexCount < 12 || set.position.data == nullptr) return false;

    std::vector<Vec3> positions(static_cast<size_t>(vertexCount));
    Vec3 boundsMin(3.0e30f, 3.0e30f, 3.0e30f);
    Vec3 boundsMax(-3.0e30f, -3.0e30f, -3.0e30f);
    for (int i = 0; i < vertexCount; ++i) {
        const float* p = reinterpret_cast<const float*>(set.position.data + static_cast<size_t>(i) * set.position.stride);
        positions[static_cast<size_t>(i)] = Vec3(p[0], p[1], p[2]);
        boundsMin.x = std::min(boundsMin.x, p[0]);
        boundsMin.y = std::min(boundsMin.y, p[1]);
        boundsMin.z = std::min(boundsMin.z, p[2]);
        boundsMax.x = std::max(boundsMax.x, p[0]);
        boundsMax.y = std::max(boundsMax.y, p[1]);
        boundsMax.z = std::max(boundsMax.z, p[2]);
    }
    const Vec3 size = boundsMax - boundsMin;
    const float longest = std::max(size.x, std::max(size.y, size.z));
    if (!(longest > 0.0f)) return false;

    // Aim for about a third of the triangles. The cube root of that target is
    // the grid resolution along the longest axis; a mesh that is flat in one
    // direction simply keeps a single cell there.
    const int triangles = indexCount / 3;
    // Vertex clustering over the primitive's own bounding box is only a fair
    // trade on a dense mesh. A facade module is a few hundred triangles spread
    // over nine metres by fourteen by eight: at a third of that triangle count
    // the grid is coarse enough to merge the front wall with the back, and the
    // building comes apart into slivers with the sky showing through. Sparse
    // primitives keep their full geometry at every distance - they cost almost
    // nothing to draw, and losing them is not a saving, it is a hole.
    if (triangles < kMinTrianglesForLod) return false;
    int cells = static_cast<int>(std::ceil(std::cbrt(static_cast<double>(triangles) * 0.35)));
    cells = std::max(2, std::min(64, cells));
    const float cellSize = longest / static_cast<float>(cells);

    const bool hasNormals = set.normal.data != nullptr && set.normal.count == vertexCount;
    const bool hasUv = set.hasUv && set.uv.data != nullptr && set.uv.count == vertexCount;

    std::unordered_map<long long, int> clusters;
    clusters.reserve(static_cast<size_t>(vertexCount));
    std::vector<int> vertexCluster(static_cast<size_t>(vertexCount), -1);
    std::vector<Vec3> sumPosition;
    std::vector<Vec3> sumNormal;
    std::vector<float> sumUv;
    std::vector<int> sumCount;

    auto cellOf = [&](float v, float origin) {
        int c = static_cast<int>(std::floor((v - origin) / cellSize));
        return std::max(0, std::min(cells - 1, c));
    };

    for (int i = 0; i < vertexCount; ++i) {
        const Vec3 p = positions[static_cast<size_t>(i)];
        const long long key = static_cast<long long>(cellOf(p.x, boundsMin.x)) * (cells * cells)
                            + static_cast<long long>(cellOf(p.y, boundsMin.y)) * cells
                            + static_cast<long long>(cellOf(p.z, boundsMin.z));
        auto found = clusters.find(key);
        int cluster;
        if (found == clusters.end()) {
            cluster = static_cast<int>(sumCount.size());
            clusters.emplace(key, cluster);
            sumPosition.push_back(Vec3(0.0f, 0.0f, 0.0f));
            sumNormal.push_back(Vec3(0.0f, 0.0f, 0.0f));
            sumUv.push_back(0.0f);
            sumUv.push_back(0.0f);
            sumCount.push_back(0);
        } else {
            cluster = found->second;
        }
        vertexCluster[static_cast<size_t>(i)] = cluster;
        sumPosition[static_cast<size_t>(cluster)] += p;
        if (hasNormals) {
            const float* n = reinterpret_cast<const float*>(set.normal.data + static_cast<size_t>(i) * set.normal.stride);
            sumNormal[static_cast<size_t>(cluster)] += Vec3(n[0], n[1], n[2]);
        }
        if (hasUv) {
            const float* uv = reinterpret_cast<const float*>(set.uv.data + static_cast<size_t>(i) * set.uv.stride);
            sumUv[static_cast<size_t>(cluster) * 2 + 0] += uv[0];
            sumUv[static_cast<size_t>(cluster) * 2 + 1] += uv[1];
        }
        sumCount[static_cast<size_t>(cluster)] += 1;
    }

    const size_t clusterCount = sumCount.size();
    if (clusterCount >= static_cast<size_t>(vertexCount)) return false;   // nothing collapsed

    out->positions.resize(clusterCount * 3);
    out->normals.resize(hasNormals ? clusterCount * 3 : 0);
    out->uvs.resize(hasUv ? clusterCount * 2 : 0);
    for (size_t c = 0; c < clusterCount; ++c) {
        const float inverse = 1.0f / static_cast<float>(sumCount[c]);
        const Vec3 p = sumPosition[c] * inverse;
        out->positions[c * 3 + 0] = p.x;
        out->positions[c * 3 + 1] = p.y;
        out->positions[c * 3 + 2] = p.z;
        if (hasNormals) {
            Vec3 n = sumNormal[c];
            const float length = Length(n);
            n = length > 1.0e-6f ? n / length : Vec3(0.0f, 1.0f, 0.0f);
            out->normals[c * 3 + 0] = n.x;
            out->normals[c * 3 + 1] = n.y;
            out->normals[c * 3 + 2] = n.z;
        }
        if (hasUv) {
            out->uvs[c * 2 + 0] = sumUv[c * 2 + 0] * inverse;
            out->uvs[c * 2 + 1] = sumUv[c * 2 + 1] * inverse;
        }
    }

    out->indices.reserve(static_cast<size_t>(indexCount));
    for (int t = 0; t + 2 < indexCount; t += 3) {
        const int a = IndexAt(indices, t + 0);
        const int b = IndexAt(indices, t + 1);
        const int c = IndexAt(indices, t + 2);
        if (a < 0 || b < 0 || c < 0 || a >= vertexCount || b >= vertexCount || c >= vertexCount) continue;
        const int ca = vertexCluster[static_cast<size_t>(a)];
        const int cb = vertexCluster[static_cast<size_t>(b)];
        const int cc = vertexCluster[static_cast<size_t>(c)];
        if (ca == cb || cb == cc || ca == cc) continue;   // collapsed to a line or a point
        out->indices.push_back(static_cast<unsigned int>(ca));
        out->indices.push_back(static_cast<unsigned int>(cb));
        out->indices.push_back(static_cast<unsigned int>(cc));
    }
    if (out->indices.size() < 3) return false;

    out->PointSetAtArrays();
    return true;
}

} // namespace

namespace {

// FNV-1a over the image bytes: a stable name for an image that has no file.
std::string EmbeddedKey(const unsigned char* data, size_t size) {
    unsigned long long hash = 1469598103934665603ULL;
    for (size_t i = 0; i < size; ++i) {
        hash ^= static_cast<unsigned long long>(data[i]);
        hash *= 1099511628211ULL;
    }
    char buffer[40];
    std::snprintf(buffer, sizeof(buffer), "embedded:%016llx", hash);
    return std::string(buffer);
}

} // namespace

bool Model::Upload(const GltfModel& source, int maxTextureSize, std::string* error) {
    // Vertex buffers, one per shared vertex array.
    vertexBuffers_.resize(source.VertexSets().size());
    for (size_t i = 0; i < source.VertexSets().size(); ++i) {
        // Normals are generated per primitive when they are missing, so hand the
        // first primitive that uses this vertex array to the uploader.
        const IndexSet* indices = nullptr;
        for (const Primitive& primitive : source.Primitives()) {
            if (primitive.vertexSet != static_cast<int>(i)) continue;
            if (primitive.indexSet >= 0) indices = &source.IndexSets()[static_cast<size_t>(primitive.indexSet)];
            break;
        }
        if (!vertexBuffers_[i].Upload(source.VertexSets()[i], indices, error)) return false;
    }

    // One mesh per primitive: the same vertex array with a different index range
    // and a different material is the normal way a city is split up.
    meshes_.resize(source.Primitives().size());
    for (size_t i = 0; i < source.Primitives().size(); ++i) {
        const Primitive& primitive = source.Primitives()[i];
        const IndexSet* indices = primitive.indexSet >= 0 ? &source.IndexSets()[static_cast<size_t>(primitive.indexSet)] : nullptr;
        if (!meshes_[i].Build(vertexBuffers_[static_cast<size_t>(primitive.vertexSet)], indices)) {
            if (error) *error = "index buffer upload failed";
            return false;
        }
        triangleCount_ += static_cast<int>(meshes_[i].Count() / 3);
    }

    // The distance level: one decimated copy per primitive, built from the same
    // CPU data the full mesh came from. A primitive that could not be collapsed
    // keeps no level 1 and the renderer falls back to the full mesh for it.
    lodMeshes_.resize(meshes_.size());
    lodVertexBuffers_.resize(meshes_.size());
    lodTriangles_ = 0;
    int decimated = 0;
    for (size_t i = 0; i < source.Primitives().size(); ++i) {
        const Primitive& primitive = source.Primitives()[i];
        if (primitive.vertexSet < 0 || static_cast<size_t>(primitive.vertexSet) >= source.VertexSets().size()) continue;
        const VertexSet& set = source.VertexSets()[static_cast<size_t>(primitive.vertexSet)];
        // A skinned primitive keeps its full mesh. The decimator carries positions,
        // normals and uvs; a level without the joint indices would be drawn
        // collapsed to the origin, which is worse than one extra draw.
        if (set.hasSkin) continue;
        const IndexSet* indices = primitive.indexSet >= 0 ? &source.IndexSets()[static_cast<size_t>(primitive.indexSet)] : nullptr;

        PackedMesh packed;
        if (!Decimate(set, indices, &packed)) continue;
        if (!lodVertexBuffers_[i].Upload(packed.set, &packed.indexSet, error)) {
            // The far level is optional: the renderer draws the full mesh when a
            // primitive has no decimated copy. Optional is not the same as silent,
            // so the reason goes out and the primitive index goes with it.
            std::fprintf(stderr, "nawah: primitive %zu has no distance level: %s\n", i,
                         (error != nullptr && !error->empty()) ? error->c_str() : "vertex upload failed");
            continue;
        }
        if (!lodMeshes_[i].Build(lodVertexBuffers_[i], &packed.indexSet)) continue;
        lodTriangles_ += static_cast<long>(lodMeshes_[i].Count() / 3);
        ++decimated;
    }
    if (decimated == 0) {
        lodMeshes_.clear();
        lodVertexBuffers_.clear();
    }

    // Textures. Only base colour is colour data; normal, metallic-roughness and
    // occlusion maps hold numbers, so they are uploaded linear. Decoding a normal
    // map through the sRGB curve bends every normal in the file.
    std::vector<bool> isColor(source.Images().size(), false);
    for (const Material& material : source.Materials()) {
        if (material.baseColorTexture >= 0 && static_cast<size_t>(material.baseColorTexture) < isColor.size()) {
            isColor[static_cast<size_t>(material.baseColorTexture)] = true;
        }
    }
    textures_.assign(source.Images().size(), nullptr);
    for (size_t i = 0; i < source.Images().size(); ++i) {
        const Image& image = source.Images()[i];
        if (image.data == nullptr || image.size == 0) continue;
        // Keyed on the file, and on how it is sampled: the same map as colour
        // data and as a normal map are two different uploads because one is
        // sRGB and one is not.
        // An image packed inside the .glb has no file to share on, so it gets a
        // key of its own and is uploaded once per model.
        // An image packed inside the .glb has no file name to share on, so it is
        // keyed on its own bytes: the same embedded image in the same file
        // placed four times down the street is one upload, not four. Keying it
        // per model instead is what put a shared map on the GPU once per
        // placement, which on a phone is the difference between a scene and a
        // crash.
        const std::string base = image.path.empty() ? EmbeddedKey(image.data, image.size) : image.path;
        const std::string key = base + (isColor[i] ? "#srgb" : "#linear") + "#" + std::to_string(maxTextureSize);
        Texture* texture = TextureCache::Acquire(key, image.data, image.size, isColor[i], maxTextureSize, error);
        if (texture == nullptr) {
            if (error) *error = "texture " + std::to_string(i) + ": " + *error;
            return false;
        }
        textures_[i] = texture;
    }

    // uv density, from the first vertex set that has texture coordinates: the
    // range the file uses against the size of the model it maps.
    uvPerMetre_ = 1.0f;
    for (const VertexSet& set : source.VertexSets()) {
        if (!set.hasUv || set.uv.data == nullptr || set.uv.count < 2) continue;
        float minU = 1.0e30f, maxU = -1.0e30f, minV = 1.0e30f, maxV = -1.0e30f;
        for (int i = 0; i < set.uv.count; ++i) {
            const float* uv = reinterpret_cast<const float*>(set.uv.data + static_cast<size_t>(i) * set.uv.stride);
            minU = std::min(minU, uv[0]); maxU = std::max(maxU, uv[0]);
            minV = std::min(minV, uv[1]); maxV = std::max(maxV, uv[1]);
        }
        const float uvRange = std::max(maxU - minU, maxV - minV);
        const Vec3 size = source.BoundsMax() - source.BoundsMin();
        const float extent = std::max(size.x, std::max(size.y, size.z));
        if (uvRange > 1.0e-6f && extent > 1.0e-6f) uvPerMetre_ = uvRange / extent;
        break;
    }

    // Batching. A kit model arrives cut into one primitive per material patch -
    // the junction piece is 49 of them - and every primitive is a draw call, paid
    // twice over once the shadow pass runs. Primitives that share a vertex array
    // and an opaque material are one index buffer and one draw instead: same
    // vertices, same material, no pixel changes. Blended materials stay separate,
    // because their draw order is what makes them look right.
    std::vector<int> primitiveMesh(source.Primitives().size());
    for (size_t i = 0; i < primitiveMesh.size(); ++i) primitiveMesh[i] = static_cast<int>(i);
    {
        std::map<std::pair<int, int>, std::vector<int>> groups;
        for (size_t i = 0; i < source.Primitives().size(); ++i) {
            const Primitive& primitive = source.Primitives()[i];
            if (primitive.indexSet < 0 || primitive.vertexSet < 0) continue;
            const bool blended = primitive.material >= 0 &&
                static_cast<size_t>(primitive.material) < source.Materials().size() &&
                source.Materials()[static_cast<size_t>(primitive.material)].alphaMode == 2;
            if (blended) continue;
            groups[{primitive.vertexSet, primitive.material}].push_back(static_cast<int>(i));
        }
        int batchedGroups = 0;
        int batchedPrimitives = 0;
        for (const auto& group : groups) {
            if (group.second.size() < 2) continue;
            std::vector<unsigned int> indices;
            bool ok = true;
            for (int primitiveIndex : group.second) {
                const Primitive& primitive = source.Primitives()[static_cast<size_t>(primitiveIndex)];
                const IndexSet& set = source.IndexSets()[static_cast<size_t>(primitive.indexSet)];
                if (set.data == nullptr || set.count <= 0) { ok = false; break; }
                const int bytes = set.componentType == 5125 ? 4 : 2;
                for (int k = 0; k < set.count; ++k) {
                    if (bytes == 4) {
                        unsigned int value = 0;
                        std::memcpy(&value, set.data + static_cast<size_t>(k) * 4u, 4u);
                        indices.push_back(value);
                    } else {
                        unsigned short value = 0;
                        std::memcpy(&value, set.data + static_cast<size_t>(k) * 2u, 2u);
                        indices.push_back(value);
                    }
                }
            }
            if (!ok || indices.empty()) continue;
            IndexSet combined;
            combined.data = reinterpret_cast<const unsigned char*>(indices.data());
            combined.count = static_cast<int>(indices.size());
            combined.componentType = 5125;
            Mesh mesh;
            if (!mesh.Build(vertexBuffers_[static_cast<size_t>(group.first.first)], &combined)) {
                std::fprintf(stderr, "nawah: %zu primitive(s) could not be batched and stay separate\n",
                             group.second.size());
                continue;
            }
            meshes_.push_back(std::move(mesh));
            const int meshIndex = static_cast<int>(meshes_.size()) - 1;
            for (int primitiveIndex : group.second) primitiveMesh[static_cast<size_t>(primitiveIndex)] = meshIndex;
            ++batchedGroups;
            batchedPrimitives += static_cast<int>(group.second.size());
        }
        if (batchedGroups > 0) {
            std::fprintf(stderr, "nawah: batched %d primitive(s) into %d draw(s)\n",
                         batchedPrimitives, batchedGroups);
        }
    }

    // Batching, second pass: the kit models are not indexed, and each primitive
    // carries its own four-vertex set, so the index merge above has nothing to
    // join. Here the vertex buffers themselves are concatenated: every opaque
    // primitive with the same material and the same attribute layout goes into
    // one vertex buffer and one index buffer, which is one draw instead of one
    // per patch. Same vertices, same material, same triangles, one state change.
    {
        struct Group {
            std::vector<float> position, normal, uv, uv1;
            std::vector<unsigned int> indices;
            std::vector<int> primitives;
            bool hasNormal = false;
            bool hasUv = false;
            bool hasUv1 = false;
            bool valid = true;
        };
        // Keyed by material and by attribute layout: a primitive without UVs cannot
        // share a vertex buffer with one that has them, so the layout is part of
        // the key rather than a reason to abandon the whole material.
        std::map<std::tuple<int, int, int, int>, Group> groups;
        for (size_t i = 0; i < source.Primitives().size(); ++i) {
            const Primitive& primitive = source.Primitives()[i];
            if (primitive.vertexSet < 0) { if (std::getenv("NAWAH_BATCH_DEBUG")) std::fprintf(stderr, "nawah:   skip %zu: no vertex set\n", i); continue; }
            if (primitiveMesh[i] != static_cast<int>(i)) { if (std::getenv("NAWAH_BATCH_DEBUG")) std::fprintf(stderr, "nawah:   skip %zu: batched by index merge\n", i); continue; }
            const bool blended = primitive.material >= 0 &&
                static_cast<size_t>(primitive.material) < source.Materials().size() &&
                source.Materials()[static_cast<size_t>(primitive.material)].alphaMode == 2;
            if (blended) continue;
            const VertexSet& set = source.VertexSets()[static_cast<size_t>(primitive.vertexSet)];
            if (set.position.data == nullptr || set.position.count <= 0) { if (std::getenv("NAWAH_BATCH_DEBUG")) std::fprintf(stderr, "nawah:   skip %zu: no position data\n", i); continue; }
            if (set.position.componentType != 5126 && set.position.componentType != 0) { if (std::getenv("NAWAH_BATCH_DEBUG")) std::fprintf(stderr, "nawah:   skip %zu: position type %d\n", i, set.position.componentType); continue; }
            if (set.normal.count > 0 && set.normal.componentType != 5126 && set.normal.componentType != 0) { if (std::getenv("NAWAH_BATCH_DEBUG")) std::fprintf(stderr, "nawah:   skip %zu: normal type %d\n", i, set.normal.componentType); continue; }
            if (set.hasUv && set.uv.componentType != 5126 && set.uv.componentType != 0) { if (std::getenv("NAWAH_BATCH_DEBUG")) std::fprintf(stderr, "nawah:   skip %zu: uv type %d\n", i, set.uv.componentType); continue; }
            if (set.hasSkin) { if (std::getenv("NAWAH_BATCH_DEBUG")) std::fprintf(stderr, "nawah:   skip %zu: skin\n", i); continue; }

            Group& group = groups[std::make_tuple(primitive.material, set.normal.count > 0 ? 1 : 0,
                                                  set.hasUv ? 1 : 0, set.hasUv1 ? 1 : 0)];
            if (group.primitives.empty()) {
                group.hasNormal = set.normal.count > 0;
                group.hasUv = set.hasUv;
                group.hasUv1 = set.hasUv1;
            }

            const unsigned int base = static_cast<unsigned int>(group.position.size() / 3u);
            for (int v = 0; v < set.position.count; ++v) {
                const float* pos = reinterpret_cast<const float*>(set.position.data + static_cast<size_t>(v) * set.position.stride);
                group.position.push_back(pos[0]); group.position.push_back(pos[1]); group.position.push_back(pos[2]);
                if (group.hasNormal) {
                    const float* nor = reinterpret_cast<const float*>(set.normal.data + static_cast<size_t>(v) * set.normal.stride);
                    group.normal.push_back(nor[0]); group.normal.push_back(nor[1]); group.normal.push_back(nor[2]);
                }
                if (group.hasUv) {
                    const float* tex = reinterpret_cast<const float*>(set.uv.data + static_cast<size_t>(v) * set.uv.stride);
                    group.uv.push_back(tex[0]); group.uv.push_back(tex[1]);
                }
                if (group.hasUv1) {
                    const float* tex = reinterpret_cast<const float*>(set.uv1.data + static_cast<size_t>(v) * set.uv1.stride);
                    group.uv1.push_back(tex[0]); group.uv1.push_back(tex[1]);
                }
            }

            if (primitive.indexSet >= 0) {
                const IndexSet& source2 = source.IndexSets()[static_cast<size_t>(primitive.indexSet)];
                for (int k = 0; k < source2.count; ++k) {
                    unsigned int value = 0;
                    if (source2.componentType == 5125) {
                        std::memcpy(&value, source2.data + static_cast<size_t>(k) * 4u, 4u);
                    } else {
                        unsigned short small = 0;
                        std::memcpy(&small, source2.data + static_cast<size_t>(k) * 2u, 2u);
                        value = small;
                    }
                    group.indices.push_back(base + value);
                }
            } else {
                for (int v = 0; v < set.position.count; ++v) {
                    group.indices.push_back(base + static_cast<unsigned int>(v));
                }
            }
            group.primitives.push_back(static_cast<int>(i));
        }

        int mergedGroups = 0;
        int mergedPrimitives = 0;
        if (std::getenv("NAWAH_BATCH_DEBUG") != nullptr) {
            std::fprintf(stderr, "nawah: batch debug: %zu primitive(s) in %zu group(s)\n",
                         source.Primitives().size(), groups.size());
            for (const auto& entry : groups) {
                std::fprintf(stderr, "nawah:   group material %d normal %d uv %d uv1 %d: %zu primitive(s)\n",
                             std::get<0>(entry.first), std::get<1>(entry.first), std::get<2>(entry.first),
                             std::get<3>(entry.first), entry.second.primitives.size());
            }
        }
        for (auto& entry : groups) {
            Group& group = entry.second;
            if (!group.valid || group.primitives.size() < 2 || group.indices.empty()) continue;

            VertexSet merged;
            merged.position.data = reinterpret_cast<const unsigned char*>(group.position.data());
            merged.position.count = static_cast<int>(group.position.size() / 3u);
            merged.position.stride = 12;
            merged.position.componentType = 5126;
            if (group.hasNormal) {
                merged.normal.data = reinterpret_cast<const unsigned char*>(group.normal.data());
                merged.normal.count = merged.position.count;
                merged.normal.stride = 12;
                merged.normal.componentType = 5126;
            }
            if (group.hasUv) {
                merged.uv.data = reinterpret_cast<const unsigned char*>(group.uv.data());
                merged.uv.count = merged.position.count;
                merged.uv.stride = 8;
                merged.uv.componentType = 5126;
                merged.hasUv = true;
            }
            if (group.hasUv1) {
                merged.uv1.data = reinterpret_cast<const unsigned char*>(group.uv1.data());
                merged.uv1.count = merged.position.count;
                merged.uv1.stride = 8;
                merged.uv1.componentType = 5126;
                merged.hasUv1 = true;
            }
            IndexSet combinedIndices;
            combinedIndices.data = reinterpret_cast<const unsigned char*>(group.indices.data());
            combinedIndices.count = static_cast<int>(group.indices.size());
            combinedIndices.componentType = 5125;

            VertexBuffer buffer;
            std::string bufferError;
            if (!buffer.Upload(merged, &combinedIndices, &bufferError)) {
                std::fprintf(stderr, "nawah: %zu primitive(s) could not be batched: %s\n",
                             group.primitives.size(), bufferError.c_str());
                continue;
            }
            Mesh mesh;
            if (!mesh.Build(buffer, &combinedIndices)) {
                std::fprintf(stderr, "nawah: %zu primitive(s) could not be batched: index upload failed\n",
                             group.primitives.size());
                continue;
            }
            vertexBuffers_.push_back(std::move(buffer));
            meshes_.push_back(std::move(mesh));
            const int meshIndex = static_cast<int>(meshes_.size()) - 1;
            for (int primitiveIndex : group.primitives) {
                primitiveMesh[static_cast<size_t>(primitiveIndex)] = meshIndex;
            }
            ++mergedGroups;
            mergedPrimitives += static_cast<int>(group.primitives.size());
        }
        if (mergedGroups > 0) {
            std::fprintf(stderr, "nawah: batched %d primitive(s) into %d draw(s) by merging vertex buffers\n",
                         mergedPrimitives, mergedGroups);
        }
    }

    materials_ = source.Materials();

    // The scene graph, the skins and the clips come along with the meshes. A
    // loader that reads them and a model that throws them away is a model that
    // can never move, which is what this engine was until now.
    nodes_ = source.Nodes();
    animations_ = source.Animations();
    skins_.clear();
    skins_.reserve(source.Skins().size());
    for (const Skin& skin : source.Skins()) {
        SkinState state;
        state.joints = skin.joints;
        state.inverseBind = skin.inverseBindMatrices;
        state.palette.assign(skin.joints.size(), Mat4());
        skins_.push_back(std::move(state));
    }
    nodeTranslation_.assign(nodes_.size(), Vec3(0.0f, 0.0f, 0.0f));
    nodeRotation_.assign(nodes_.size(), Vec4(0.0f, 0.0f, 0.0f, 1.0f));
    nodeScale_.assign(nodes_.size(), Vec3(1.0f, 1.0f, 1.0f));
    nodeLocal_.assign(nodes_.size(), Mat4());
    nodeWorld_.assign(nodes_.size(), Mat4());
    for (size_t i = 0; i < nodes_.size(); ++i) {
        Decompose(nodes_[i].local, &nodeTranslation_[i], &nodeRotation_[i], &nodeScale_[i]);
        nodeLocal_[i] = nodes_[i].local;
        nodeWorld_[i] = nodes_[i].local;
    }
    if (!animations_.empty()) currentClip_ = 0;

    vertexCount_ = source.VertexCount();
    boundsMin_ = source.BoundsMin();
    boundsMax_ = source.BoundsMax();

    for (const Instance& instance : source.Instances()) {
        // Primitives that were batched now share one mesh and one material, so the
        // instance needs one draw for them, not one per primitive they came from.
        std::set<std::pair<int, int>> drawn;
        for (int primitiveIndex : source.Meshes()[static_cast<size_t>(instance.mesh)].primitives) {
            DrawCall call;
            call.mesh = primitiveMesh[static_cast<size_t>(primitiveIndex)];
            call.material = source.Primitives()[static_cast<size_t>(primitiveIndex)].material;
            call.skin = instance.skin;
            // A skinned instance's own node transform is not applied: the joint
            // palette already contains it, and applying both would move the model
            // by its node twice. Its placement still applies, which is how a
            // person is put on a pavement.
            call.world = instance.skin >= 0 ? Mat4() : instance.world;
            if (!drawn.insert({call.mesh, call.material}).second) continue;
            drawCalls_.push_back(call);
        }
    }

    std::fprintf(stderr, "nawah: uploaded %d draw(s), %d triangles, %d vertices, %d texture(s), %.1f MB of textures\n",
                 DrawCount(), triangleCount_, vertexCount_, TextureCount(),
                 static_cast<double>(TextureBytes()) / (1024.0 * 1024.0));
    if (!source.Skins().empty() || !source.Animations().empty()) {
        int skinnedInstances = 0;
        for (const Instance& instance : source.Instances()) if (instance.skin >= 0) ++skinnedInstances;
        int joints = 0;
        for (const Skin& skin : source.Skins()) joints += static_cast<int>(skin.joints.size());
        std::fprintf(stderr, "nawah: file carries %d skin(s) with %d joint(s), %d animation(s), %d skinned instance(s)\n",
                     static_cast<int>(source.Skins().size()), joints,
                     static_cast<int>(source.Animations().size()), skinnedInstances);
        for (const Animation& animation : source.Animations()) {
            std::fprintf(stderr, "nawah:   animation '%s', %d channel(s), %d sampler(s), %.2f s\n",
                         animation.name.c_str(), static_cast<int>(animation.channels.size()),
                         static_cast<int>(animation.samplers.size()), static_cast<double>(animation.duration));
        }
    }

    if (Levels() > 1) {
        std::fprintf(stderr, "nawah: distance level built, %ld triangles (%.0f%% of full), model %.1f m across\n",
                     lodTriangles_,
                     triangleCount_ > 0 ? 100.0 * static_cast<double>(lodTriangles_) / static_cast<double>(triangleCount_) : 0.0,
                     static_cast<double>(Radius() * 2.0f));
    }
    return true;
}

const Mesh& Model::MeshAt(int index, int level) const {
    if (level > 0 && static_cast<size_t>(index) < lodMeshes_.size() && lodMeshes_[static_cast<size_t>(index)].Count() > 0) {
        return lodMeshes_[static_cast<size_t>(index)];
    }
    return meshes_[static_cast<size_t>(index)];
}

long Model::LodTriangleCount(int level) const {
    if (level > 0 && Levels() > 1) return lodTriangles_;
    return static_cast<long>(triangleCount_);
}

long Model::TextureBytes() const {
    long total = 0;
    for (const Texture* texture : textures_) {
        if (texture == nullptr || !texture->Valid()) continue;
        total += texture->Bytes();
    }
    return total;
}

void Model::Destroy() {
    for (Mesh& mesh : lodMeshes_) mesh.Destroy();
    lodMeshes_.clear();
    for (VertexBuffer& buffer : lodVertexBuffers_) buffer.Destroy();
    lodVertexBuffers_.clear();
    lodTriangles_ = 0;
    for (Mesh& mesh : meshes_) mesh.Destroy();
    meshes_.clear();
    for (VertexBuffer& buffer : vertexBuffers_) buffer.Destroy();
    vertexBuffers_.clear();
    // Not destroyed here: every texture is shared and the cache owns it.
    textures_.clear();
    materials_.clear();
    drawCalls_.clear();
    triangleCount_ = vertexCount_ = 0;
}

// ---- animation -------------------------------------------------------------

const char* Model::ClipName(int index) const {
    if (index < 0 || index >= static_cast<int>(animations_.size())) return "";
    return animations_[static_cast<size_t>(index)].name.c_str();
}

int Model::FindClip(const char* name) const {
    if (name == nullptr) return -1;
    for (size_t i = 0; i < animations_.size(); ++i) {
        if (animations_[i].name == name) return static_cast<int>(i);
    }
    // Exporters are careless with case and with the word "Armature|" in front of
    // a clip name, so a name that matches the end of the clip's own name counts.
    for (size_t i = 0; i < animations_.size(); ++i) {
        const std::string& clipName = animations_[i].name;
        if (clipName.size() < strlen(name)) continue;
        if (clipName.compare(clipName.size() - strlen(name), strlen(name), name) == 0) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

bool Model::PlayClip(int index, bool loop) {
    if (index < 0 || index >= static_cast<int>(animations_.size())) return false;
    if (index == currentClip_ && loop == clipLoops_) return true;   // already playing
    currentClip_ = index;
    clipLoops_ = loop;
    clipTime_ = 0.0f;
    return true;
}

bool Model::PlayClip(const char* name, bool loop) {
    return PlayClip(FindClip(name), loop);
}

void Model::SeekClip(float seconds) {
    if (currentClip_ < 0 || currentClip_ >= static_cast<int>(animations_.size())) return;
    const Animation& clip = animations_[static_cast<size_t>(currentClip_)];
    if (!(clip.duration > 0.0f)) {
        clipTime_ = 0.0f;
        return;
    }
    clipTime_ = std::fmod(seconds, clip.duration);
    if (clipTime_ < 0.0f) clipTime_ += clip.duration;
}

void Model::SetHeadLook(float yawDegrees, float pitchDegrees) {
    headYaw_ = yawDegrees;
    headPitch_ = pitchDegrees;
}

float Model::ClipDuration() const {
    if (currentClip_ < 0 || currentClip_ >= static_cast<int>(animations_.size())) return 0.0f;
    return animations_[static_cast<size_t>(currentClip_)].duration;
}

bool Model::IsSkinned(int skin) const {
    return skin >= 0 && static_cast<size_t>(skin) < skins_.size() && !skins_[static_cast<size_t>(skin)].palette.empty();
}

int Model::JointCount(int skin) const {
    if (skin < 0 || static_cast<size_t>(skin) >= skins_.size()) return 0;
    return static_cast<int>(skins_[static_cast<size_t>(skin)].palette.size());
}

const float* Model::JointPalette(int skin) const {
    if (skin < 0 || static_cast<size_t>(skin) >= skins_.size()) return nullptr;
    const std::vector<Mat4>& palette = skins_[static_cast<size_t>(skin)].palette;
    if (palette.empty()) return nullptr;
    return palette[0].m;
}

void Model::UpdateAnimation(float dt) {
    if (animations_.empty() || nodes_.empty()) return;
    if (currentClip_ < 0 || currentClip_ >= static_cast<int>(animations_.size())) return;
    const Animation& clip = animations_[static_cast<size_t>(currentClip_)];

    clipTime_ += dt * animationSpeed_;
    if (clip.duration > 0.0f) {
        if (clipLoops_) {
            clipTime_ = std::fmod(clipTime_, clip.duration);
            if (clipTime_ < 0.0f) clipTime_ += clip.duration;
        } else if (clipTime_ > clip.duration) {
            clipTime_ = clip.duration;
        }
    } else {
        clipTime_ = 0.0f;
    }

    // Every frame starts from the pose the file was written in. A clip that
    // animates one leg and leaves the rest alone would otherwise inherit last
    // frame's shoulder, and a model that has been posed once could never stand
    // still again.
    for (size_t i = 0; i < nodes_.size(); ++i) {
        Decompose(nodes_[i].local, &nodeTranslation_[i], &nodeRotation_[i], &nodeScale_[i]);
    }

    for (const AnimationChannel& channel : clip.channels) {
        if (channel.node < 0 || static_cast<size_t>(channel.node) >= nodes_.size()) continue;
        if (channel.sampler < 0 || static_cast<size_t>(channel.sampler) >= clip.samplers.size()) continue;
        const AnimationSampler& sampler = clip.samplers[static_cast<size_t>(channel.sampler)];
        if (sampler.times.empty()) continue;
        const size_t node = static_cast<size_t>(channel.node);

        if (channel.path == 1) {
            if (sampler.components != 4) continue;
            float values[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            if (sampler.interpolation == 2 && !warnedCubicSpline_) {
                warnedCubicSpline_ = true;
                std::fprintf(stderr, "nawah: '%s' is a CUBICSPLINE clip; its tangents are ignored and the key values are used\n",
                             clip.name.c_str());
            }
            if (SampleAt(sampler, clipTime_, values, 4) != nullptr) {
                // The sampler already blended the two keys; a normalised result is
                // what a rotation matrix needs, and a lerp between two unit
                // quaternions is not one until it is normalised.
                float length = std::sqrt(values[0] * values[0] + values[1] * values[1] +
                                         values[2] * values[2] + values[3] * values[3]);
                if (length < 1.0e-6f) { values[0] = values[1] = values[2] = 0.0f; values[3] = 1.0f; length = 1.0f; }
                nodeRotation_[node] = Vec4(values[0] / length, values[1] / length, values[2] / length, values[3] / length);
            }
        } else {
            if (sampler.components != 3) continue;
            float values[3] = {0.0f, 0.0f, 0.0f};
            if (SampleAt(sampler, clipTime_, values, 3) == nullptr) continue;
            if (channel.path == 0) nodeTranslation_[node] = Vec3(values[0], values[1], values[2]);
            else nodeScale_[node] = Vec3(values[0], values[1], values[2]);
        }
    }

    // A head turned where the clip does not look. Applied to the sampled local
    // rotation of the head bone, before the node matrices are built, so the
    // palette carries it like any other pose.
    if (headYaw_ != 0.0f || headPitch_ != 0.0f) {
        if (headNode_ == -2) {
            headNode_ = -1;
            for (size_t i = 0; i < nodes_.size(); ++i) {
                const std::string& name = nodes_[i].name;
                if (name == "head" || name == "Head" || name == "mixamorig:Head") { headNode_ = static_cast<int>(i); break; }
            }
        }
        if (headNode_ >= 0 && static_cast<size_t>(headNode_) < nodes_.size()) {
            const float halfYaw = headYaw_ * 0.5f * 3.14159265358979323846f / 180.0f;
            const float halfPitch = headPitch_ * 0.5f * 3.14159265358979323846f / 180.0f;
            const Vec4 turn(0.0f, std::sin(halfYaw), 0.0f, std::cos(halfYaw));
            const Vec4 tilt(std::sin(halfPitch), 0.0f, 0.0f, std::cos(halfPitch));
            const Vec4& a = turn;   // yaw first
            const Vec4& b = tilt;   // then pitch
            const Vec4 extra(a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
                             a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
                             a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
                             a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z);
            Vec4& rotation = nodeRotation_[static_cast<size_t>(headNode_)];
            const float x = rotation.w * extra.x + rotation.x * extra.w + rotation.y * extra.z - rotation.z * extra.y;
            const float y = rotation.w * extra.y - rotation.x * extra.z + rotation.y * extra.w + rotation.z * extra.x;
            const float z = rotation.w * extra.z + rotation.x * extra.y - rotation.y * extra.x + rotation.z * extra.w;
            const float w = rotation.w * extra.w - rotation.x * extra.x - rotation.y * extra.y - rotation.z * extra.z;
            const float length = std::sqrt(x * x + y * y + z * z + w * w);
            if (length > 1.0e-6f) rotation = Vec4(x / length, y / length, z / length, w / length);
        }
    }

    for (size_t i = 0; i < nodes_.size(); ++i) {
        nodeLocal_[i] = Mat4::Translation(nodeTranslation_[i]) *
                        Mat4::FromQuaternion(nodeRotation_[i].x, nodeRotation_[i].y, nodeRotation_[i].z, nodeRotation_[i].w) *
                        Mat4::Scale(nodeScale_[i]);
    }    // Parents before children. A file may list a child before its parent, so a
    // node walks up to its nearest unresolved ancestor and the chain is filled in
    // from there; the depth guard is for a malformed file with a cycle in it.
    std::vector<char> resolved(nodes_.size(), 0);
    for (size_t start = 0; start < nodes_.size(); ++start) {
        int chain[64];
        int depth = 0;
        int index = static_cast<int>(start);
        while (index >= 0 && static_cast<size_t>(index) < nodes_.size() &&
               !resolved[static_cast<size_t>(index)] && depth < 64) {
            chain[depth++] = index;
            index = nodes_[static_cast<size_t>(index)].parent;
        }
        for (int k = depth - 1; k >= 0; --k) {
            const int node = chain[k];
            const int parent = nodes_[static_cast<size_t>(node)].parent;
            if (parent >= 0 && static_cast<size_t>(parent) < nodes_.size()) {
                nodeWorld_[static_cast<size_t>(node)] = nodeWorld_[static_cast<size_t>(parent)] * nodeLocal_[static_cast<size_t>(node)];
            } else {
                nodeWorld_[static_cast<size_t>(node)] = nodeLocal_[static_cast<size_t>(node)];
            }
            resolved[static_cast<size_t>(node)] = 1;
        }
    }

    if (std::getenv("NAWAH_POSE_DEBUG") != nullptr) {
        static bool dumped = false;
        if (!dumped) {
            dumped = true;
            std::fprintf(stderr, "pose: %zu nodes, clip '%s' at %.3f s, %zu skins\n",
                         nodes_.size(), clip.name.c_str(), static_cast<double>(clipTime_), skins_.size());
            for (size_t i = 0; i < nodes_.size() && i < 14; ++i) {
                const Mat4& w = nodeWorld_[i];
                std::fprintf(stderr, "pose: node %zu '%s' parent %d localT (%.2f %.2f %.2f) worldT (%.2f %.2f %.2f) scale (%.2f %.2f %.2f)\n",
                             i, nodes_[i].name.c_str(), nodes_[i].parent,
                             static_cast<double>(nodes_[i].local.m[12]), static_cast<double>(nodes_[i].local.m[13]),
                             static_cast<double>(nodes_[i].local.m[14]),
                             static_cast<double>(w.m[12]), static_cast<double>(w.m[13]), static_cast<double>(w.m[14]),
                             static_cast<double>(Length(Vec3(w.m[0], w.m[1], w.m[2]))),
                             static_cast<double>(Length(Vec3(w.m[4], w.m[5], w.m[6]))),
                             static_cast<double>(Length(Vec3(w.m[8], w.m[9], w.m[10]))));
            }
        }
    }

    for (SkinState& skin : skins_) {
        for (size_t j = 0; j < skin.joints.size() && j < skin.palette.size(); ++j) {
            const int joint = skin.joints[j];
            if (joint < 0 || static_cast<size_t>(joint) >= nodeWorld_.size()) {
                skin.palette[j] = Mat4();
                continue;
            }
            const Mat4 inverseBind = j < skin.inverseBind.size() ? skin.inverseBind[j] : Mat4();
            skin.palette[j] = nodeWorld_[static_cast<size_t>(joint)] * inverseBind;
        }
    }
}

} // namespace nawah
