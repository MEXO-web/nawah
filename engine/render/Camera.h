#pragma once
#include "../math/Math.h"

namespace nawah {

// A free camera: a position, a yaw, a pitch and a field of view. It only
// produces matrices; it never touches the GPU, so anything can be rendered from
// anywhere.
class Camera {
public:
    Camera();

    void SetAspect(float aspect);
    void SetPosition(const Vec3& position) { position_ = position; }
    void LookAt(const Vec3& target);

    // Mouse or finger movement in pixels. Positive x turns right.
    void ApplyLook(float deltaXPixels, float deltaYPixels);
    // How far the view may tip, in radians. A hand on a phone can drag past
    // straight down in one flick, and a camera under the ground or staring at its
    // own feet has lost the horizon the person was building against.
    float Yaw() const { return yaw_; }
    float Pitch() const { return pitch_; }
    void SetPitchLimits(float minRadians, float maxRadians) {
        pitchMin_ = minRadians;
        pitchMax_ = maxRadians;
        if (pitch_ < pitchMin_) pitch_ = pitchMin_;
        if (pitch_ > pitchMax_) pitch_ = pitchMax_;
    }

    // Axes are -1..1. `fast` is the sprint modifier.
    void Move(float forwardAxis, float rightAxis, float upAxis, float deltaSeconds, bool fast);

    Mat4 View() const;
    Mat4 Projection() const;
    Mat4 ViewProjection() const { return Projection() * View(); }

    Vec3 Position() const { return position_; }
    Vec3 Forward() const;
    Vec3 Right() const;

    float FovY() const { return fovYRadians_; }
    void SetFovDegrees(float degrees) { fovYRadians_ = Radians(Clamp(degrees, 20.0f, 100.0f)); }
    void SetClipPlanes(float nearZ, float farZ) { nearZ_ = nearZ; farZ_ = farZ; }
    float NearZ() const { return nearZ_; }
    float FarZ() const { return farZ_; }

    // Speed in metres per second at the current sprint state.
    float Speed(bool fast) const;

private:
    Vec3 position_;
    float yaw_;      // radians, 0 looks down -Z
    float pitch_;
    float pitchMin_ = -1.55334303f;   // -89 degrees
    float pitchMax_ = 1.55334303f;    // +89 degrees    // radians, positive looks up
    float fovYRadians_;
    float nearZ_;
    float farZ_;
    float aspect_;
};

} // namespace nawah
