#include "SelectionLabel.h"

#include <cmath>
#include <cstdio>

namespace nawah {

const char* const kSelectionHint = "اختر قطعة من الشريط";

std::string FormatSelectionLabel(const SelectionView& view) {
    if (!view.hasSelection || view.name.empty()) return kSelectionHint;
    double x = view.x;
    double z = view.z;
    // A piece lands on half metres, so -0.0 would print as "-0.0" and read like
    // a fault. It is the same number as 0.0 and it should look the same.
    if (std::fabs(x) < 0.05) x = 0.0;
    if (std::fabs(z) < 0.05) z = 0.0;
    const int turn = static_cast<int>(view.turnDegrees + (view.turnDegrees < 0.0 ? -0.5 : 0.5));
    // A number inside an Arabic line is reordered by the bidi algorithm: the sign
    // and the digits can come out in the wrong order, which is how a piece sitting
    // on the grid read "-0.0" on the phone. The isolates (U+2066 LRI, U+2069 PDI)
    // keep each number in reading order, and the sign is dropped before printing,
    // so a piece on the grid never reads as negative.
    char line[460];
    std::snprintf(line, sizeof(line),
                  "%s · الموضع \u2066%.1f، %.1f\u2069 · الدوران \u2066%d°\u2069 · الحجم \u2066%.2f\u2069",
                  view.name.c_str(), x, z, turn, view.scale);
    return std::string(line);
}

} // namespace nawah
