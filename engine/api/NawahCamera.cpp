#include "NawahCamera.h"

namespace {
struct Vec3 { double x = 0, y = 0, z = 0; };

// Set from the platform, read by the renderer. Plain doubles so the values are
// exactly what the caller passed; no engine types cross the ABI.
Vec3 g_eye{0.0, 1.65, 0.0};
Vec3 g_target{0.0, 1.65, -1.0};
bool g_active = false;
Vec3 g_currentEye{0.0, 1.65, 0.0};
Vec3 g_currentLook{0.0, 1.65, -1.0};
}  // namespace

namespace nawah {

// The renderer calls this once per frame, after it has built its own view.
// Returns true when the override was applied: it has written eye and look, and
// the renderer should use them instead of the values it just computed.
bool CameraOverrideApply(Vec3& eye, Vec3& look) {
  g_currentEye = eye;
  g_currentLook = look;
  if (!g_active) return false;
  eye = g_eye;
  look = g_target;
  return true;
}

}  // namespace nawah

extern "C" {

void NawahSetCameraPosition(double x, double y, double z) {
  g_eye = {x, y, z};
  g_active = true;
}

void NawahSetCameraTarget(double x, double y, double z) {
  g_target = {x, y, z};
  g_active = true;
}

void NawahClearCameraOverride(void) { g_active = false; }

int NawahCameraOverrideActive(void) { return g_active ? 1 : 0; }

void NawahCameraEye(double* out3) {
  if (!out3) return;
  out3[0] = g_currentEye.x;
  out3[1] = g_currentEye.y;
  out3[2] = g_currentEye.z;
}

void NawahCameraLook(double* out3) {
  if (!out3) return;
  out3[0] = g_currentLook.x;
  out3[1] = g_currentLook.y;
  out3[2] = g_currentLook.z;
}

}  // extern "C"
