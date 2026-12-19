#include "Scene.h"

namespace nawah {

Scene::Scene() {}

void Scene::Apply(const SceneDescription& description) {
    name_ = description.name;
    light_ = description.light;
    sky_ = description.sky;
    camera_.SetFovDegrees(description.cameraFovDegrees);

    if (description.hasCamera) {
        camera_.SetPosition(description.cameraPosition);
        camera_.LookAt(description.cameraTarget);
        startPosition_ = description.cameraPosition;
        startTarget_ = description.cameraTarget;
        hasStart_ = true;
    }
}

void Scene::FrameBounds(const Vec3& boundsMin, const Vec3& boundsMax) {
    const Vec3 center = (boundsMin + boundsMax) * 0.5f;
    const Vec3 size = boundsMax - boundsMin;
    const float radius = 0.5f * std::sqrt(size.x * size.x + size.y * size.y + size.z * size.z);

    // Back off far enough that the whole box fits the vertical field of view,
    // then lift the camera so a flat city is not seen edge-on.
    const float distance = radius / std::tan(camera_.FovY() * 0.5f) * 1.15f;
    const Vec3 position = center + Vec3(distance * 0.45f, distance * 0.55f, distance * 0.75f);

    camera_.SetPosition(position);
    camera_.LookAt(center);
    camera_.SetClipPlanes(0.5f, distance * 8.0f + radius * 4.0f);

    startPosition_ = position;
    startTarget_ = center;
    hasStart_ = true;
}

void Scene::Update(double deltaSeconds, const Input& input) {
    const float dt = static_cast<float>(deltaSeconds);

    if (input.recenter && hasStart_) {
        camera_.SetPosition(startPosition_);
        camera_.LookAt(startTarget_);
    }

    camera_.ApplyLook(input.lookDeltaX, input.lookDeltaY);
    camera_.Move(input.moveForward, input.moveRight, input.moveUp, dt, input.sprint);
}

} // namespace nawah
