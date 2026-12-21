#pragma once
// What the label under the bar says about the piece the buttons act on.
//
// The engine builds this from its own selection, so a caller cannot hand it a
// stale name or a zero where a piece is: there is one answer, and it is the
// piece that was just placed.
#include <string>

namespace nawah {

struct SelectionView {
    bool hasSelection = false;
    std::string name;
    double x = 0.0;
    double z = 0.0;
    double turnDegrees = 0.0;
    double scale = 1.0;
};

// Shown when nothing is selected: say what to do, not what is missing.
extern const char* const kSelectionHint;

std::string FormatSelectionLabel(const SelectionView& view);

} // namespace nawah
