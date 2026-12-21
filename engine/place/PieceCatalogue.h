#pragma once
// The pieces a bar can offer. One list, in the engine, so the page and the phone
// cannot drift apart: a piece added here appears on both. A path is relative to
// the app root, which is why the store house, served beside the web build, is
// written as "../nawah-store/models/poly-farmhouse.glb".
#include <string>

namespace nawah {

struct PieceKind {
    const char* label;   // what a person reads
    const char* path;    // the model, relative to the app root
};

int PieceKindCount();
const PieceKind& PieceKindAt(int index);

// The name to show for a piece that has just been placed: its catalogue label
// when the path is one of ours, otherwise the file's own name without its
// folder and extension ("sedan.glb" -> "sedan"). Never empty for a real path,
// so a label built from it can never read as "nothing selected".
std::string PieceNameForPath(const std::string& path);

} // namespace nawah
