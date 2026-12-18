#include "Scene.h"

namespace nawah {

Scene::Scene()
    : angleX_(0.0f), angleY_(0.0f),
      speedX_(0.45f),    // radians per second
      speedY_(0.70f) {}

void Scene::Update(double deltaSeconds) {
    const float dt = static_cast<float>(deltaSeconds);
    angleX_ += speedX_ * dt;
    angleY_ += speedY_ * dt;

    // Keep the angles small so precision never drifts over a long session.
    const float twoPi = 6.2831853f;
    if (angleX_ > twoPi) angleX_ -= twoPi;
    if (angleY_ > twoPi) angleY_ -= twoPi;
}

Mat4 Scene::CubeMatrix() const {
    return Mat4::RotationY(angleY_) * Mat4::RotationX(angleX_);
}

} // namespace nawah
