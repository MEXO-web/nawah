#pragma once
#include <string>
#include <vector>

#include "../math/Math.h"
#include "../render/Renderer.h"

namespace nawah {

class Platform;

// A scene is a small text file, not a binary asset: one line per setting, `#`
// for comments. It is deliberately boring so it can be read, diffed and edited
// by hand while the editor does not exist yet.
// One model line in a scene: a file, and where that file sits in the world.
// The transform is an instance transform, so the same file can appear many
// times without copying it: a road block repeated down a street, six of the
// same tree along a kerb.
struct ModelPlacement {
    std::string path;
    // Optional: `name <id>` on the model line. The host page uses it to move one
    // instance at runtime; a scene that names nothing still has names, built
    // from the path and the instance's place in the file.
    std::string name;
    // How this placed instance behaves: "solid" (stands, blocks, does not move),
    // "ghost" (visible, no collision at all) or "physical" (falls, can be pushed,
    // comes to rest). It belongs to the instance, not to the model, so the same
    // model placed twice can be solid in one place and a ghost in another, and it
    // lives in the scene file, so it survives a reload.
    std::string mode = "solid";
    // Whether the piece is drawn and simulated at all. An inactive piece is
    // still in the scene - it keeps its transform and its place in the list -
    // it is simply not there: the inspector's Active checkbox, and what the
    // UI document's hierarchy calls the Active state.
    bool active = true;
    // A colour override on top of the model's own material: "#rrggbb", or empty
    // for none, which draws the .glb's material as it was authored.
    std::string colour;
    // Hidden is not inactive. A hidden piece is not drawn, but it is still
    // there: it still collides, still falls, still blocks the walker. Active
    // takes it out of the world; visibility only takes it off the screen.
    bool visible = true;
    // Which collision layer the piece is on. The number is stored now; the
    // physics filter that reads it is the layer system's own work.
    int layer = 0;
    Vec3 position = Vec3(0.0f, 0.0f, 0.0f);
    float rotationYDegrees = 0.0f;
    float scale = 1.0f;
    // A texture cap for this model, overriding the scene's. A surface's budget
    // is not one number: a photogrammetry scan stretched over a whole building
    // needs every texel it has, and a brick wall tiled every 0.75 m is already
    // at 683 texels a metre at 512. 0 means use the scene's.
    int maxTextureSize = 0;
};

struct SceneDescription {
    std::string name = "Untitled";
    // A scene can hold as many models as it likes; each one is a separate file.
    std::vector<ModelPlacement> models;
    std::string pathPath;
    std::string environmentPath;   // optional HDRI for image-based lighting
    std::string scriptPath;        // optional Lua script, called once per frame
    float environmentIntensity = 1.0f;      // optional camera path, played by time

    Vec3 cameraPosition = Vec3(0.0f, 40.0f, 80.0f);
    Vec3 cameraTarget = Vec3(0.0f, 0.0f, 0.0f);
    float cameraFovDegrees = 55.0f;
    int maxTextureSize = 0;    // 0 keeps the file's own texture size
    // Distance LOD, as a multiple of each model's own radius. 0 keeps the
    // engine defaults (6 and 20), so a scene that says nothing still gets them.
    float lodNearScale = 0.0f;
    float lodFarScale = 0.0f;

    // A per-material surface tweak: material.detail <name> <metres> <rotation>,
    // plus material.tint r g b and material.roughnessFloor f.
    bool hasMaterialDetail = false;
    std::string materialDetailName = "asphalt";
    float materialDetailRepeat = 7.0f;
    float materialDetailRotation = 0.45f;
    Vec3 materialTint = Vec3(0.62f, 0.61f, 0.59f);
    float materialRoughnessFloor = 0.55f;
    // material.wetness f: how much of the matched surface is standing water.
    // 0 is dry asphalt; 1 turns the puddles fully mirror-smooth. The puddles
    // are procedural, so a wet road costs no extra texture.
    float materialWetness = 0.0f;
    // The materials a scene says are road surfaces, as a comma list. Written by
    // tools/material-registry.py from the roles it decides, so the shader acts on
    // roles and the scene carries the result rather than a hand-typed guess.
    std::string materialWetNames;
    // The materials that carry a clear coat, decided by role in
    // tools/material-registry.py and written here by the scene.
    std::string materialCoatNames;

    // Water. A scene that says water.level gets the engine's water surface at
    // that height; everything else has a default.
    bool hasWater = false;
    float waterLevel = 0.0f;
    float waterSize = 400.0f;
    float waterWaveStrength = 1.0f;
    float waterSpeed = 1.0f;
    bool hasCamera = false;      // false: frame the model's bounds instead

    DirectionalLight light;
    Sky sky;
};

// Parses the text of a scene file. Unknown keys are an error: a typo in a scene
// should not silently do nothing.
bool ParseSceneText(const std::string& text, SceneDescription* out, std::string* error);

// Reads the file through the platform layer and parses it.
bool LoadSceneFile(Platform& platform, const std::string& path, SceneDescription* out, std::string* error);

} // namespace nawah
