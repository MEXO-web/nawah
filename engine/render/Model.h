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
    // A merged colour-only draw has no material of its own; this says whether it
    // was built from unlit materials, which are drawn without lighting.
    bool unlit = false;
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

    // Distance LOD. Level 0 is the file as it was written; level 1 is a
    // decimated copy built here at load time, so any model gets a second level
    // without the artist having to supply one. A primitive that was too small
    // to collapse has no level 1 and falls back to the full mesh.
    const Mesh& MeshAt(int index, int level) const;
    int Levels() const { return lodMeshes_.empty() ? 1 : 2; }
    long LodTriangleCount(int level) const;

    // Size of the model in its own space: the LOD distances are a multiple of
    // this, so a tree and a city block get different thresholds from their own
    // size rather than from one number picked for the whole scene.
    Vec3 LocalCenter() const { return (boundsMin_ + boundsMax_) * 0.5f; }
    float Radius() const { return Length((boundsMax_ - boundsMin_) * 0.5f); }

    // How many uv units the file's own coordinates use per metre of surface.
    // A scene that wants a repeat every N metres multiplies this by N, which
    // turns a repeat distance into a texture coordinate scale.
    float UvPerMetre() const { return uvPerMetre_; }
    const std::vector<Material>& Materials() const { return materials_; }
    // Shared with every other model that names the same image; the texture
    // cache owns them, so a model never destroys one.
    const std::vector<Texture*>& Textures() const { return textures_; }
    const Vec3& BoundsMin() const { return boundsMin_; }
    const Vec3& BoundsMax() const { return boundsMax_; }

    // Where this copy of the file sits in the world. Identity until a scene
    // says otherwise, so a single-model scene behaves exactly as before.
    void SetPlacement(const Mat4& placement) { placement_ = placement; }

    // The file this copy came from. Two placements of one file share every
    // buffer, material and texture, which is what makes them one instanced draw
    // instead of two draws of the same thing.
    void SetSourcePath(const std::string& path) { sourcePath_ = path; }
    const std::string& SourcePath() const { return sourcePath_; }
    const Mat4& Placement() const { return placement_; }

    // How this instance is marked: solid pieces are drawn as they are, a ghost
    // is drawn see-through, and a physical piece carries a colour of its own so
    // the three states are told apart on the screen and not only in the label.
    void SetLook(const Vec3& tint, float alpha) { tint_ = tint; alpha_ = alpha; }
    const Vec3& Tint() const { return tint_; }
    float Alpha() const { return alpha_; }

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
    std::vector<Texture*> textures_;
    std::vector<DrawCall> drawCalls_;
    std::string sourcePath_;
    std::vector<Mesh> lodMeshes_;   // level 1, one per primitive; empty Count() means none
    std::vector<VertexBuffer> lodVertexBuffers_;
    long lodTriangles_ = 0;
    float uvPerMetre_ = 1.0f;
    Mat4 placement_;
    Vec3 tint_ = Vec3(1.0f, 1.0f, 1.0f);
    float alpha_ = 1.0f;

    Vec3 boundsMin_;
    Vec3 boundsMax_;
    int triangleCount_ = 0;
    int vertexCount_ = 0;
};

} // namespace nawah
