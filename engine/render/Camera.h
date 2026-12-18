#pragma once
#include "../math/Math.h"

namespace nawah {

// A fixed perspective camera looking at the origin. It only produces matrices;
// it never touches the GPU, so the scene can be rendered from anywhere.
class Camera {
public:
    Camera();

    void SetAspect(float aspect);

    Mat4 View() const;
    Mat4 Projection() const;

private:
    Vec3 eye_;
    Vec3 target_;
    Vec3 up_;
    float fovYRadians_;
    float nearZ_;
    float farZ_;
    float aspect_;
};

} // namespace nawah
