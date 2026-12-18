#include "Platform.h"
#include <cstdio>

#if defined(__ANDROID__)
#include "android/AndroidPlatform.h"
#elif defined(__EMSCRIPTEN__)
#include "web/WebPlatform.h"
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

#else

// Desktop builds exist so the engine core can be compiled and checked on a
// development machine. There is no desktop window yet: that is phase 2 work.
namespace {

class NullPlatform : public Platform {
public:
    bool Init() override {
        std::fprintf(stderr,
            "No desktop window in phase 1. Build for Android (see README) to see the cube.\n");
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
