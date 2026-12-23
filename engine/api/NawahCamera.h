#pragma once

// Camera override: a platform that wants a specific view (an editor, a capture
// tool, a cutscene) sets an eye and a target here and the renderer uses them
// instead of the walker's camera. Clearing it returns control to the walker.
//
// The renderer keeps ownership of the camera; this is only a request. Nothing
// in the engine reads these values unless NawahCameraOverrideActive() is 1.

#ifdef __cplusplus
extern "C" {
#endif

// Eye position in world units (metres, same space as NawahCameraPosition).
void NawahSetCameraPosition(double x, double y, double z);

// Look-at target in world units.
void NawahSetCameraTarget(double x, double y, double z);

// Hand the camera back to the walker.
void NawahClearCameraOverride(void);

// 1 while an override is set, 0 otherwise.
int NawahCameraOverrideActive(void);

// The current eye position, whether it came from the walker or the override.
void NawahCameraEye(double* out3);
// The current look-at target.
void NawahCameraLook(double* out3);

#ifdef __cplusplus
}
#endif
