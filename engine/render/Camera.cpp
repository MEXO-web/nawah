#include "Camera.h"

namespace nawah {

Camera::Camera()
    : position_(0.0f, 30.0f, 60.0f),
      yaw_(0.0f),
      pitch_(0.0f),
      fovYRadians_(Radians(55.0f)),
      nearZ_(0.5f),
      farZ_(20000.0f),
      aspect_(1.0f) {}

void Camera::SetAspect(float aspect) {
    aspect_ = aspect > 0.0f ? aspect : 1.0f;
}

void Camera::LookAt(const Vec3& target) {
    const Vec3 to = Normalize(target - position_);
    pitch_ = std::asin(Clamp(to.y, -1.0f, 1.0f));
    yaw_ = std::atan2(to.x, -to.z);
}

void Camera::ApplyLook(float deltaXPixels, float deltaYPixels) {
    const float sensitivity = 0.0022f;   // radians per pixel: about 0.13 degrees
    yaw_ += deltaXPixels * sensitivity;
    pitch_ -= deltaYPixels * sensitivity;
    const float limit = Radians(89.0f);
    pitch_ = Clamp(pitch_, -limit, limit);
}

Vec3 Camera::Forward() const {
    const float cp = std::cos(pitch_);
    return Vec3(cp * std::sin(yaw_), std::sin(pitch_), -cp * std::cos(yaw_));
}

Vec3 Camera::Right() const {
    return Normalize(Cross(Forward(), Vec3(0.0f, 1.0f, 0.0f)));
}

float Camera::Speed(bool fast) const {
    return fast ? 220.0f : 60.0f;   // metres per second: a city block is about 100 m
}

void Camera::Move(float forwardAxis, float rightAxis, float upAxis, float deltaSeconds, bool fast) {
    if (forwardAxis == 0.0f && rightAxis == 0.0f && upAxis == 0.0f) return;
    const Vec3 forward = Forward();
    const Vec3 right = Right();
    Vec3 direction = forward * forwardAxis + right * rightAxis + Vec3(0.0f, 1.0f, 0.0f) * upAxis;
    if (Length(direction) > 1e-6f) direction = Normalize(direction);
    position_ += direction * (Speed(fast) * deltaSeconds);
}

Mat4 Camera::View() const {
    return Mat4::LookAt(position_, position_ + Forward(), Vec3(0.0f, 1.0f, 0.0f));
}

Mat4 Camera::Projection() const {
    return Mat4::Perspective(fovYRadians_, aspect_, nearZ_, farZ_);
}

} // namespace nawah
