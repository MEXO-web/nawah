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
    // Which skin poses this draw, or -1 for a mesh drawn as the file wrote it. A
    // skinned draw's own node transform is not applied: the joints already carry
    // it, and applying both moves the model twice.
    int skin = -1;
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
    const Mat4& Placement() const { return placement_; }

    // How this instance is marked: solid pieces are drawn as they are, a ghost
    // is drawn see-through, and a physical piece carries a colour of its own so
    // the three states are told apart on the screen and not only in the label.
    void SetLook(const Vec3& tint, float alpha) { tint_ = tint; alpha_ = alpha; }
    const Vec3& Tint() const { return tint_; }
    float Alpha() const { return alpha_; }

    // ---- animation ---------------------------------------------------------
    // A clip is played on the model, not on the renderer: sampling keyframes is
    // arithmetic over the file's own nodes, and the renderer's job is to draw
    // what it is handed. UpdateAnimation rebuilds the joint palette; the renderer
    // uploads it once per draw.
    bool HasAnimation() const { return !animations_.empty(); }
    int ClipCount() const { return static_cast<int>(animations_.size()); }
    const char* ClipName(int index) const;
    int FindClip(const char* name) const;
    bool PlayClip(const char* name, bool loop = true);
    bool PlayClip(int index, bool loop = true);
    // Move the playhead of the clip that is already playing, wrapped into it. A
    // street of people sharing one walk cycle starts every body on the same foot
    // otherwise: they are all spawned on frame zero and every clip starts at
    // zero, so the crowd lifts the same leg at the same instant.
    void SeekClip(float seconds);
    // Turn the head where the clip does not: an offset in degrees applied after
    // the clip is sampled, yaw around y and pitch around x. Two people facing
    // each other still stare past each other otherwise, because every clip looks
    // straight ahead.
    void SetHeadLook(float yawDegrees, float pitchDegrees);
    int CurrentClip() const { return currentClip_; }
    float ClipTime() const { return clipTime_; }
    float ClipDuration() const;
    // Advances the clip and rebuilds every skin's palette. Does nothing at all on
    // a model with no clips, so a scene can call it on everything it draws.
    void UpdateAnimation(float dt);
    void SetAnimationSpeed(float speed) { animationSpeed_ = speed; }
    float AnimationSpeed() const { return animationSpeed_; }
    // True when this skin has a palette to upload and the draw should be posed.
    bool IsSkinned(int skin) const;
    int JointCount(int skin) const;
    // 16 floats per joint, model space, ready for glUniformMatrix4fv.
    const float* JointPalette(int skin) const;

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
    std::vector<Mesh> lodMeshes_;   // level 1, one per primitive; empty Count() means none
    std::vector<VertexBuffer> lodVertexBuffers_;
    long lodTriangles_ = 0;
    // ---- animation state ---------------------------------------------------
    struct SkinState {
        std::vector<int> joints;
        std::vector<Mat4> inverseBind;
        std::vector<Mat4> palette;
    };
    std::vector<Node> nodes_;              // the file's scene graph, for posing
    std::vector<SkinState> skins_;
    std::vector<Animation> animations_;
    std::vector<Vec3> nodeTranslation_;
    std::vector<Vec4> nodeRotation_;       // xyzw
    std::vector<Vec3> nodeScale_;
    std::vector<Mat4> nodeLocal_;
    std::vector<Mat4> nodeWorld_;
    int currentClip_ = -1;
    float clipTime_ = 0.0f;
    bool clipLoops_ = true;
    float animationSpeed_ = 1.0f;
    int headNode_ = -2;                    // -2 not looked for yet, -1 none
    float headYaw_ = 0.0f;
    float headPitch_ = 0.0f;
    bool warnedCubicSpline_ = false;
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
