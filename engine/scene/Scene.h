#pragma once
#include <string>

#include "../math/Math.h"
#include "../platform/Platform.h"
#include "../render/Camera.h"
#include "../render/Renderer.h"
#include "SceneFile.h"

namespace nawah {

// What is in the world and how it moves: the camera, the light and the sky. The
// scene has no idea a GPU exists; it produces the state the renderer reads.
class Scene {
public:
    Scene();

    void Apply(const SceneDescription& description);

    // Frames the camera on a box. Used when a scene does not pin one, so any
    // model opens at a sensible distance instead of inside a wall.
    void FrameBounds(const Vec3& boundsMin, const Vec3& boundsMax);

    void Update(double deltaSeconds, const Input& input);

    Camera& GetCamera() { return camera_; }
    const Camera& GetCamera() const { return camera_; }
    const DirectionalLight& GetLight() const { return light_; }
    const Sky& GetSky() const { return sky_; }
    const std::string& Name() const { return name_; }

private:
    Camera camera_;
    DirectionalLight light_;
    Sky sky_;
    std::string name_;

    // Where the scene says the camera starts, so R can put it back.
    Vec3 startPosition_;
    Vec3 startTarget_;
    bool hasStart_ = false;
};

} // namespace nawah
