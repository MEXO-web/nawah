#include "Camera.h"

namespace nawah {

Camera::Camera()
    : eye_(0.0f, 1.6f, 4.0f),
      target_(0.0f, 0.0f, 0.0f),
      up_(0.0f, 1.0f, 0.0f),
      fovYRadians_(1.0471976f),   // 60 degrees
      nearZ_(0.1f),
      farZ_(100.0f),
      aspect_(1.0f) {}

void Camera::SetAspect(float aspect) {
    aspect_ = aspect > 0.0f ? aspect : 1.0f;
}

Mat4 Camera::View() const {
    return Mat4::LookAt(eye_, target_, up_);
}

Mat4 Camera::Projection() const {
    return Mat4::Perspective(fovYRadians_, aspect_, nearZ_, farZ_);
}

} // namespace nawah
