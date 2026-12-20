#pragma once
#include <string>
#include <vector>

#include "Mesh.h"
#include "Texture.h"
#include "../asset/Gltf.h"

namespace nawah {

// One draw: which mesh, which material, and where it sits in the world.
struct DrawCall {
    int mesh = 0;
    int material = -1;
    Mat4 world;
};

// The GPU side of a loaded glTF file: vertex buffers, index buffers, textures
// and materials. Uploading is the only expensive thing the engine does at start
// up, so the numbers it produces are what the Hub reports.
class Model {
public:
    bool Upload(const GltfModel& source, int maxTextureSize, std::string* error);
    void Destroy();

    const std::vector<DrawCall>& DrawCalls() const { return drawCalls_; }
    const Mesh& MeshAt(int index) const { return meshes_[static_cast<size_t>(index)]; }
    const std::vector<Material>& Materials() const { return materials_; }
    const std::vector<Texture>& Textures() const { return textures_; }
    const Vec3& BoundsMin() const { return boundsMin_; }
    const Vec3& BoundsMax() const { return boundsMax_; }

    // Where this copy of the file sits in the world. Identity until a scene
    // says otherwise, so a single-model scene behaves exactly as before.
    void SetPlacement(const Mat4& placement) { placement_ = placement; }
    const Mat4& Placement() const { return placement_; }

    int TriangleCount() const { return triangleCount_; }
    int VertexCount() const { return vertexCount_; }
    int TextureCount() const { return static_cast<int>(textures_.size()); }
    // RGBA bytes actually resident on the GPU, mipmaps included. This is the
    // number that runs out, so the engine prints it instead of guessing.
    long TextureBytes() const;
    int DrawCount() const { return static_cast<int>(drawCalls_.size()); }

private:
    std::vector<VertexBuffer> vertexBuffers_;
    std::vector<Mesh> meshes_;
    std::vector<Material> materials_;
    std::vector<Texture> textures_;
    std::vector<DrawCall> drawCalls_;
    Mat4 placement_;

    Vec3 boundsMin_;
    Vec3 boundsMax_;
    int triangleCount_ = 0;
    int vertexCount_ = 0;
};

} // namespace nawah
