#include "NawahCamera.h"

#include "../render/Camera.h"

namespace {

// What the platform asked for. Held in the engine's own vector type so the
// values cross into the camera without a conversion step.
nawah::Vec3 g_eye(0.0f, 1.65f, 0.0f);
nawah::Vec3 g_target(0.0f, 1.65f, -1.0f);
bool g_active = false;

// Where the character camera was for this frame, kept so clearing the override
// can put the camera back at once instead of waiting for the next frame.
nawah::Vec3 g_walkerEye(0.0f, 1.65f, 0.0f);
nawah::Vec3 g_walkerLook(0.0f, 1.65f, -1.0f);
bool g_haveWalker = false;

// The live camera, set once by the renderer. Nothing here owns it.
nawah::Camera* g_camera = nullptr;

}  // namespace

namespace nawah {

void CameraOverrideAttach(Camera* camera) { g_camera = camera; }

void CameraOverrideRemember(const Vec3& eye, const Vec3& look) {
  g_walkerEye = eye;
  g_walkerLook = look;
  g_haveWalker = true;
}

bool CameraOverrideApply() {
  if (!g_active || g_camera == nullptr) return false;
  g_camera->SetPosition(g_eye);
  g_camera->LookAt(g_target);
  return true;
}

void CameraOverrideRestore() {
  if (g_camera == nullptr || !g_haveWalker) return;
  g_camera->SetPosition(g_walkerEye);
  g_camera->LookAt(g_walkerLook);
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
  // Snap back on this call: the caller asked for control back now, not on the
  // frame after this one.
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
