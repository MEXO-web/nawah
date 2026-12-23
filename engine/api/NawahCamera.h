#pragma once

// Emscripten is only one of the platforms this file is built for: NAWAH_CORE
// compiles for the desktop and for Android as well. The Emscripten header and
// its export macro are therefore pulled in only when Emscripten is the
// compiler, and defined away everywhere else, so g++ sees the same file.
#if defined(__EMSCRIPTEN__)
#include <emscripten/emscripten.h>
#else
#ifndef EMSCRIPTEN_KEEPALIVE
#define EMSCRIPTEN_KEEPALIVE
#endif
#endif

#include "../math/Math.h"

namespace nawah {

class Camera;

// Behaviour, stated in one place:
//
//   - While an override is set, the walker keeps simulating normally but does
//     not write to the camera that is being displayed. The override owns the
//     view; the walker's own state keeps advancing underneath, unseen.
//   - Clearing the override returns the camera to the walker's pose as it is
//     at the moment of clearing - not to a pose captured earlier - inside the
//     clearing call itself, so control is back before the next frame.

// Who owns the camera, and when:
//
//   - The renderer owns the camera object. It creates it, keeps it for the
//     life of the frame loop, and hands it over once with
//     CameraOverrideAttach(). Nothing in this file allocates, frees or owns it.
//   - With no override set, the character camera owns the view. In play mode
//     the walker updates the character camera every frame, and that camera is
//     the one the renderer draws through.
//   - While an override is set - from NawahSetCameraPosition or
//     NawahSetCameraTarget until NawahClearCameraOverride - the override owns
//     the view: Apply() writes the override pose onto the camera, and the
//     renderer must not copy the walker's pose over it. The walker keeps its
//     own state and keeps simulating underneath.
//   - Clearing hands ownership back on that same call: Restore() asks the
//     walker for its pose at that instant, writes it to the camera, and the
//     character camera owns the view again from the next frame on.

// The camera this override drives. The renderer calls this once, with the
// camera it renders through - the walker's camera in play mode.
void CameraOverrideAttach(Camera* camera);

// How to ask the walker where its camera is right now. The renderer supplies
// this once. It is called at the moment the override is cleared, so the camera
// returns to the pose the walker would have at that instant - not to a pose
// captured earlier.
using WalkerPoseFn = void (*)(Vec3& eye, Vec3& look);
void CameraOverrideAttachWalkerPose(WalkerPoseFn fn);

// Fallback pose, used only when no provider has been attached.
void CameraOverrideRemember(const Vec3& eye, const Vec3& look);

// Applies the override to the attached camera and returns true when one is set.
//
// Call it once per frame, AFTER the character camera has been updated for the
// frame and BEFORE the sky and the geometry are drawn. During play the override
// takes the camera over from the character camera, and the change is visible on
// the frame it is applied to.
//
// While this returns true the renderer must not copy the walker's pose onto the
// camera: the override owns the view, and the walker keeps its own state
// underneath, updating normally, unseen.
bool CameraOverrideApply();

// Puts the attached camera back on the walker's pose, asked for at this moment.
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

// Hand the camera back to the walker. The camera snaps to the walker's pose as
// it is at this instant; it does not wait for the next frame and does not use a
// pose captured earlier.
void NawahClearCameraOverride(void);

// 1 while an override is set, 0 otherwise.
int NawahCameraOverrideActive(void);

// The eye position and look-at target the camera is actually using this frame.
void NawahCameraEye(double* out3);
void NawahCameraLook(double* out3);

#ifdef __cplusplus
}
#endif

