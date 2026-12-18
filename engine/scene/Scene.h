#pragma once
#include "../math/Math.h"

namespace nawah {

// What is in the world and how it moves. Phase 1 holds one cube that turns on its
// own. The scene has no idea a GPU exists.
class Scene {
public:
    Scene();

    void Update(double deltaSeconds);

    // Model matrix of the cube for this frame.
    Mat4 CubeMatrix() const;

private:
    float angleX_;
    float angleY_;
    float speedX_;
    float speedY_;
};

} // namespace nawah
