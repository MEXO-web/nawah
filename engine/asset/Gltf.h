#pragma once
// A glTF 2.0 reader for the subset a static world needs: the binary .glb
// container, nodes and their transforms, meshes made of indexed triangles,
// PBR base-colour materials, and images embedded in the file.
//
// It is not a general glTF implementation. It reads what exporters actually
// write for a city or a prop, and it stops with a readable message on anything
// it does not understand instead of drawing something wrong.
//
// Skinning, animation, morph targets, sparse accessors, Draco compression and
// the KHR extension set are out of scope for now. When one of those turns up the
// loader says so by name.
#include <cstdint>
#include <string>
#include <vector>

#include "../math/Math.h"

namespace nawah {

// One accessor's data, already laid out the way the GPU wants it: three floats
// per position, three per normal, two per texture coordinate.
struct VertexStream {
    const unsigned char* data = nullptr;   // points into the model's file bytes or a packed copy
    int count = 0;
    int stride = 0;                        // bytes between consecutive elements
    int componentType = 0;                 // 5121 uint8, 5123 uint16, 5126 float
};

struct VertexSet {
    VertexStream position;
    VertexStream normal;
    VertexStream uv;
    VertexStream uv1;          // TEXCOORD_1, used by occlusion maps
    // Skinning inputs. JOINTS_0 is four joint indices per vertex, WEIGHTS_0 the
    // four weights that go with them. They are read as they sit in the file and
    // converted when the vertex buffer is built.
    VertexStream joints;
    VertexStream weights;
    bool hasUv = false;
    bool hasUv1 = false;
    bool hasSkin = false;
};

struct IndexSet {
    const unsigned char* data = nullptr;
    int count = 0;
    int componentType = 0;                 // 5123 = uint16, 5125 = uint32
};

struct Material {
    std::string name;
    Vec4 baseColorFactor = Vec4(1.0f, 1.0f, 1.0f, 1.0f);
    int baseColorTexture = -1;             // index into images, -1 for none
    int normalTexture = -1;                // tangent-space normal map, -1 for none
    int metallicRoughnessTexture = -1;     // G = roughness, B = metalness, -1 for none
    int occlusionTexture = -1;             // R = ambient occlusion, -1 for none
    float occlusionStrength = 1.0f;
    float normalScale = 1.0f;              // how far the map is allowed to bend the normal
    // glTF alphaMode: 0 = OPAQUE, 1 = MASK (alpha test), 2 = BLEND.
    int alphaMode = 0;
    float alphaCutoff = 0.5f;
    float metallicFactor = 1.0f;
    float roughnessFactor = 1.0f;
    bool doubleSided = false;
    // How much of the environment this surface reflects. Glass needs it low: a
    // large flat pane at a grazing angle reflects the whole sky back at you and
    // reads as a panel painted on the wall rather than as a window. A metal
    // fitting wants it high. Set from the material's extras in the glTF, so a
    // kit can say it per material instead of one global knob.
    float specularScale = 1.0f;
    // KHR_materials_unlit: the lighting is baked into the base colour map, so
    // the surface must be drawn as the photograph and not lit again.
    bool unlit = false;
};

struct Primitive {
    int vertexSet = -1;
    int indexSet = -1;
    int material = -1;
};

struct Image {
    const unsigned char* data = nullptr;
    size_t size = 0;
    std::string mimeType;
    std::string name;
    // The file this image came from, when it lives beside the .glb. Two models
    // that name the same file share one upload; the path is what they are keyed
    // on, not the material, or two materials naming one map would still upload
    // it twice.
    std::string path;
};

struct Instance {
    int mesh = -1;
    int skin = -1;             // index into Skins(), -1 for a static mesh
    Mat4 world;
};

// One node of the scene graph: its own transform and who its parent is. A joint
// is just a node index, so posing a skin means walking this list.
struct Node {
    std::string name;
    Mat4 local;
    int parent = -1;
};

// The joints a skinned primitive is bound to, plus the matrices that undo the
// bind pose. Both are needed: the joint palette at runtime is
// world(joint) * inverseBindMatrix(joint).
struct Skin {
    std::string name;
    std::vector<int> joints;                 // node indices
    std::vector<Mat4> inverseBindMatrices;   // one per joint
    int skeleton = -1;
};

// One sampler: keyframe times and the values they map to. A rotation value is a
// quaternion (4 floats), a translation or scale is 3.
struct AnimationSampler {
    std::vector<float> times;
    std::vector<float> values;
    int components = 3;
    int interpolation = 0;     // 0 LINEAR, 1 STEP, 2 CUBICSPLINE
};

struct AnimationChannel {
    int node = -1;
    int path = 0;              // 0 translation, 1 rotation, 2 scale
    int sampler = -1;
};

struct Animation {
    std::string name;
    std::vector<AnimationSampler> samplers;
    std::vector<AnimationChannel> channels;
    float duration = 0.0f;
};

struct MeshInfo {
    std::string name;
    std::vector<int> primitives;
};

// Called for a file the model refers to but does not contain (an image with a
// relative uri, which is how most exporters write textures that sit next to the
// .glb). Returns false when the file cannot be read.
using ExternalFileLoader = bool (*)(void* user, const char* path, std::vector<unsigned char>* out);

// Resolves a sidecar path a .glb names (a texture, usually) against the model's
// own directory. True when the result stays inside the project tree, false when
// it would climb above the project root or is absolute, a drive letter or a URL.
bool ResolveAssetPath(const std::string& basePath, const std::string& uri, std::string* out);

class GltfModel {
public:
    // Parses the file. The bytes are kept: every pointer handed out points into
    // them, so a loaded model owns its own memory and the caller can drop the
    // buffer it passed in.
    bool Load(std::vector<unsigned char> bytes, std::string* error);

    // Same, but able to resolve files the .glb points at. `basePath` is the
    // model's own directory, with a trailing slash.
    bool Load(std::vector<unsigned char> bytes, const std::string& basePath,
              ExternalFileLoader loader, void* user, std::string* error);

    const std::vector<VertexSet>& VertexSets() const { return vertexSets_; }
    const std::vector<IndexSet>& IndexSets() const { return indexSets_; }
    const std::vector<Primitive>& Primitives() const { return primitives_; }
    const std::vector<Material>& Materials() const { return materials_; }
    const std::vector<Image>& Images() const { return images_; }
    const std::vector<MeshInfo>& Meshes() const { return meshes_; }
    const std::vector<Instance>& Instances() const { return instances_; }
    const std::vector<Node>& Nodes() const { return nodes_; }
    const std::vector<Skin>& Skins() const { return skins_; }
    const std::vector<Animation>& Animations() const { return animations_; }

    Vec3 BoundsMin() const { return boundsMin_; }
    Vec3 BoundsMax() const { return boundsMax_; }
    size_t TriangleCount() const { return triangleCount_; }
    size_t VertexCount() const { return vertexCount_; }
    const std::string& Generator() const { return generator_; }
    const std::string& SourceName() const { return sourceName_; }

    // Drops the file bytes once the GPU has its own copy. A city at 8192 is
    // 315 MB that nothing needs after upload.
    void ReleaseSource() {
        bytes_.clear();
        bytes_.shrink_to_fit();
        packed_.clear();
    }

private:
    bool Fail(const std::string& message, std::string* error);

    std::vector<unsigned char> bytes_;
    std::vector<VertexSet> vertexSets_;
    std::vector<IndexSet> indexSets_;
    std::vector<Primitive> primitives_;
    std::vector<Material> materials_;
    std::vector<Image> images_;
    std::vector<MeshInfo> meshes_;
    std::vector<Instance> instances_;
    std::vector<Node> nodes_;
    std::vector<Skin> skins_;
    std::vector<Animation> animations_;

    // Buffers this class had to build itself (strided accessors, missing normals).
    std::vector<std::vector<unsigned char>> packed_;

    // Files loaded from beside the model, kept alive for the same reason.
    std::vector<std::vector<unsigned char>> externalFiles_;

    Vec3 boundsMin_ = Vec3(0.0f, 0.0f, 0.0f);
    Vec3 boundsMax_ = Vec3(0.0f, 0.0f, 0.0f);
    size_t triangleCount_ = 0;
    size_t vertexCount_ = 0;
    std::string generator_;
    std::string sourceName_;
};

} // namespace nawah
