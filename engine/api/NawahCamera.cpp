#include "NawahCamera.h"

#include "../render/Camera.h"

namespace {

// What the platform asked for. Held in the engine's own vector type so the
// values cross into the camera without a conversion step.
nawah::Vec3 g_eye(0.0f, 1.65f, 0.0f);
nawah::Vec3 g_target(0.0f, 1.65f, -1.0f);
bool g_active = false;

// Asks the walker for its camera pose at the moment of the call.
nawah::WalkerPoseFn g_walkerPose = nullptr;

// Only used when no provider is attached.
nawah::Vec3 g_fallbackEye(0.0f, 1.65f, 0.0f);
nawah::Vec3 g_fallbackLook(0.0f, 1.65f, -1.0f);
bool g_haveFallback = false;

// The live camera, set once by the renderer. Nothing here owns it.
nawah::Camera* g_camera = nullptr;

}  // namespace

namespace nawah {

void CameraOverrideAttach(Camera* camera) { g_camera = camera; }

void CameraOverrideAttachWalkerPose(WalkerPoseFn fn) { g_walkerPose = fn; }

void CameraOverrideRemember(const Vec3& eye, const Vec3& look) {
  g_fallbackEye = eye;
  g_fallbackLook = look;
  g_haveFallback = true;
}

bool CameraOverrideApply() {
  if (!g_active || g_camera == nullptr) return false;
  g_camera->SetPosition(g_eye);
  g_camera->LookAt(g_target);
  return true;
}

void CameraOverrideRestore() {
  if (g_camera == nullptr) return;

  // Ask for the walker's pose now, not for one captured earlier: the walker
  // keeps moving while the override holds the view.
  if (g_walkerPose != nullptr) {
    Vec3 eye(0.0f, 0.0f, 0.0f);
    Vec3 look(0.0f, 0.0f, 0.0f);
    g_walkerPose(eye, look);
    g_camera->SetPosition(eye);
    g_camera->LookAt(look);
    return;
  }

  if (!g_haveFallback) return;
  g_camera->SetPosition(g_fallbackEye);
  g_camera->LookAt(g_fallbackLook);
}

void CameraOverrideRead(Vec3& eye, Vec3& look) {
  if (g_camera == nullptr) {
    eye = g_eye;
    look = g_target;
    return;
  }
  eye = g_camera->Position();
  const Vec3 forward = g_camera->Forward();
  look = Vec3(eye.x + forward.x, eye.y + forward.y, eye.z + forward.z);
}

}  // namespace nawah

extern "C" {

EMSCRIPTEN_KEEPALIVE void NawahSetCameraPosition(double x, double y, double z) {
  g_eye = nawah::Vec3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z));
  g_active = true;
}

EMSCRIPTEN_KEEPALIVE void NawahSetCameraTarget(double x, double y, double z) {
  g_target = nawah::Vec3(static_cast<float>(x), static_cast<float>(y), static_cast<float>(z));
  g_active = true;
}

EMSCRIPTEN_KEEPALIVE void NawahClearCameraOverride(void) {
  g_active = false;
  // Restore on this call, from the walker's pose as it is right now.
  nawah::CameraOverrideRestore();
}

EMSCRIPTEN_KEEPALIVE int NawahCameraOverrideActive(void) { return g_active ? 1 : 0; }

EMSCRIPTEN_KEEPALIVE void NawahCameraEye(double* out3) {
  if (out3 == nullptr) return;
  nawah::Vec3 eye, look;
  nawah::CameraOverrideRead(eye, look);
  out3[0] = eye.x;
  out3[1] = eye.y;
  out3[2] = eye.z;
}

EMSCRIPTEN_KEEPALIVE void NawahCameraLook(double* out3) {
  if (out3 == nullptr) return;
  nawah::Vec3 eye, look;
  nawah::CameraOverrideRead(eye, look);
  out3[0] = look.x;
  out3[1] = look.y;
  out3[2] = look.z;
}

}  // extern "C"
