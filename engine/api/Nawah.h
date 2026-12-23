#pragma once

// The engine's placement surface, for any platform layer that is not the page.
//
// The page and the phone go through the same functions: a request is recorded
// and the engine's own frame loop applies it between frames, because loading a
// piece is a file to read and textures to upload, and doing that inside a UI
// callback stalls the frame it was clicked in.
//
// A placement is therefore two steps for the caller:
//
//   1. NawahPlaceKind() or NawahPlaceAt() records the request and returns 1.
//   2. Poll NawahApplied() until it changes, then read the result:
//        NawahPlaceResult()   1 if the piece landed, 0 if it did not
//        NawahPlaceError()    why it did not, when it did not
//        NawahSelected()      1-based index of the piece just placed, or 0
//        NawahSelectedX/Z/Turn/Scale   where it landed, for the label
//
// The piece catalogue lives in the engine (NawahPieceKindCount/Label/Path), so
// a bar built from it cannot drift from the page's.

#ifdef __cplusplus
extern "C" {
#endif

// ---- placing ---------------------------------------------------------------

// Place piece number `kind` from the catalogue at (x, z), turned by
// `yawDegrees`, and scaled by `scale`. Pass scale 0 to have the engine fit a
// catalogue model to the street the way a click does. Returns 1 if the request
// was recorded, 0 if the kind is out of range.
int NawahPlaceKind(int kind, double x, double z, double yawDegrees, double scale);

// Place any model by path, at an exact position. scale 0 fits it, as above.
int NawahPlaceAt(const char* path, double x, double z, double turn, double scale,
                 const char* mode);

// Place the piece in front of the camera, fitted, on the building line if it is
// a building. This is what a click on the bar does.
int NawahPlaceInFront(const char* path);

// ---- adjusting what is selected -------------------------------------------
// The adjust row: move the selected piece by (dx, dz), turn it by degrees, and
// محاذاة to put it back on the half-metre grid. Snap governs a drag.
int NawahNudge(double dx, double dz);
int NawahTurn(double degrees);
int NawahSetSnap(int on);
int NawahSnap(void);

// ---- reading back ----------------------------------------------------------

int NawahApplied(void);          // moves by one for every request applied
int NawahPlaceResult(void);      // 1 the last request landed, 0 it did not
const char* NawahPlaceError(void);
int NawahSelected(void);         // 1-based index of the selected piece, 0 none
// The line under the bar: the piece's name and where it sits, built from the
// engine's own selection. The hint when nothing is selected. A caller shows
// this and cannot pass a stale name or a zero of its own.
const char* NawahSelectedLabel(void);
// محاذاة: put the selected piece back on the half-metre grid.
int NawahSnapSelected(void);
double NawahSelectedX(void);
double NawahSelectedZ(void);
double NawahSelectedTurn(void);
double NawahSelectedScale(void);

// ---- the pieces the scene holds -------------------------------------------

int NawahPieceCount(void);
const char* NawahPiecePath(int index);
const char* NawahPieceMode(int index);
int NawahPieceActive(int index);
int NawahSetPieceActive(int index, int on);
int NawahPieceVisible(int index);
int NawahSetPieceVisible(int index, int on);
const char* NawahPieceColour(int index);
int NawahSetPieceColour(int index, const char* colour);
int NawahPieceLayer(int index);
int NawahSetPieceLayer(int index, int layer);
double NawahPieceX(int index);
double NawahPieceZ(int index);
double NawahPieceTurn(int index);
double NawahPieceScale(int index);
void NawahClearPieces(void);     // empties what the caller placed, keeps the scene's own

// ---- the editor's panels ---------------------------------------------------
// The bar could place, nudge and turn; a hierarchy and an inspector need to pick
// a piece from a list, write a transform, delete one and frame one. These are
// requests like the rest: the frame loop applies them, and NawahApplied() moves
// when it has, so a panel reads back a value the engine has taken.
int NawahSelectIndex(int index);              // returns index+1, or 0 when there is no such piece
int NawahSetPieceTransform(int index, double x, double z, double turn, double scale);
int NawahRemovePiece(int index);
int NawahFocusSelected(void);
// Hang one piece from another, or from the root when parentIndex is negative.
// Refused when it would make a cycle: NawahPlaceResult is 0 and
// NawahPlaceError says why.
int NawahSetPieceParent(int index, int parentIndex);
int NawahPieceParent(int index);   // -1 for the root
// One frame while paused, for the Step button; 0 when the engine is not paused.
int NawahStepOnce(void);

// ---- the catalogue ---------------------------------------------------------

int NawahPieceKindCount(void);
const char* NawahPieceKindLabel(int kind);
const char* NawahPieceKindPath(int kind);

// ---- the street a person saves --------------------------------------------
// The same JSON the page writes: {schema, name, pieces:[{p,x,z,r,s,m}]}. The
// engine writes and reads it, so both platforms save the same bytes and a
// street built in the browser opens on the phone.
void NawahSetStreetName(const char* name);
const char* NawahStreetName(void);
int NawahSaveStreet(const char* path);   // 1 written, 0 not; see NawahStreetError
int NawahLoadStreet(const char* path);   // 1 queued, 0 not; see NawahStreetError
const char* NawahStreetError(void);

// ---- the camera ------------------------------------------------------------

// A scene's camera path is a showcase: it walks the camera on its own. A
// platform that builds calls this once and keeps the camera.
void NawahFreeCamera(void);
void NawahSetPaused(int paused);

#ifdef __cplusplus
}
#endif
