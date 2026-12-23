#pragma once

#include <emscripten/emscripten.h>

#include "../math/Math.h"

namespace nawah {

class Camera;

// The camera this override drives. The renderer calls this once, with the
// camera it renders through - the walker's camera in play mode.
void CameraOverrideAttach(Camera* camera);

// Records where the character camera is for this frame. Call it after the
// character camera has been updated and before CameraOverrideApply. This is the
// pose the camera snaps back to when the override is cleared.
void CameraOverrideRemember(const Vec3& eye, const Vec3& look);

// Applies the override to the attached camera and returns true when one is set.
//
// Call it once per frame, AFTER the character camera has been updated for the
// frame and BEFORE the sky and the geometry are drawn. During play the override
// takes the camera over from the character camera, and the change is visible on
// the frame it is applied to. With no override set the camera is left exactly
// as it was.
bool CameraOverrideApply();

// Puts the attached camera back on the remembered character pose, at once.
// Called when the override is cleared, so control returns on that call rather
// than on the next frame.
void CameraOverrideRestore();

// Reads the camera as it is used for this frame: the eye position and the point
// it looks at. This reads the live camera, not the requested override, so a
// caller sees where the view actually ended up.
void CameraOverrideRead(Vec3& eye, Vec3& look);

}  // namespace nawah

#ifdef __cplusplus
extern "C" {
#endif

// Eye position in world units, the same space as NawahCameraPosition.
void NawahSetCameraPosition(double x, double y, double z);

// Look-at target in world units.
void NawahSetCameraTarget(double x, double y, double z);

// Hand the camera back to the walker. The camera snaps to the character pose on
// this call; it does not wait for the next frame.
void NawahClearCameraOverride(void);

// 1 while an override is set, 0 otherwise.
int NawahCameraOverrideActive(void);

// The eye position and look-at target the camera is actually using this frame.
void NawahCameraEye(double* out3);
void NawahCameraLook(double* out3);

#ifdef __cplusplus
}
#endif
