#include "Platform.h"
#include <cstdio>

#if defined(__ANDROID__)
#include "android/AndroidPlatform.h"
#elif defined(__EMSCRIPTEN__)
#include "web/WebPlatform.h"
#elif defined(NAWAH_NATIVE)
#include "native/NativePlatform.h"
#endif

namespace nawah {

#if defined(__ANDROID__)

Platform* CreatePlatform() {
    // The Android platform needs the android_app pointer, so it is constructed in
    // android_main() instead of here. This function is never called on Android.
    return nullptr;
}

#elif defined(__EMSCRIPTEN__)

Platform* CreatePlatform() { return new WebPlatform(); }

#elif defined(NAWAH_NATIVE)

Platform* CreatePlatform() { return new NativePlatform(); }

#else

// A build for a desktop with no platform file of its own: the engine core still
// compiles, which is what a syntax check on a new machine needs.
namespace {

class NullPlatform : public Platform {
public:
    bool Init() override {
        std::fprintf(stderr, "No platform for this target. Build with -DNAWAH_NATIVE for the offscreen renderer.\n");
        return false;
    }
    void Shutdown() override {}
    bool PumpEvents() override { return false; }
    void SwapBuffers() override {}
    int Width() const override { return 0; }
    int Height() const override { return 0; }
    double TimeSeconds() const override { return 0.0; }
};

} // namespace

Platform* CreatePlatform() { return new NullPlatform(); }

#endif

} // namespace nawah
