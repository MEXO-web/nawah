#pragma once

// What the device can hold.
//
// The engine was built and measured on a desktop, and every default was chosen
// there: a 4096 shadow map, a canvas at twice the CSS size, textures at the
// size the file carries. On the phone this has to run on — a 2020 entry-level
// handset with a PowerVR GE8320 and 3 GB of memory shared with Chrome — those
// defaults are most of the memory and most of the frame.
//
// So the defaults live here, in one place, and one function at startup picks
// them from what the browser reports about the device. The rule is: start at
// the floor and climb only when the device proves it is not that phone.
namespace nawah {

struct QualitySettings {
    // Named for the log and for the page, not used in a branch.
    const char* tier = "high";
    int tierNumber = 2;       // 0 low, 1 mid, 2 high
    int shadowSize = 4096;    // square, DEPTH_COMPONENT24: 4 bytes a texel
    int textureMax = 0;       // 0 keeps the size the file carries
    float ratioCap = 2.0f;    // canvas pixels per CSS pixel
};

extern QualitySettings g_quality;

} // namespace nawah
