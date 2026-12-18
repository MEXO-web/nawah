#pragma once
// The platform layer is everything that knows about the operating system: a surface
// to draw on, a GL context, the event queue, and the clock. The renderer and the
// scene never call the OS directly, so a second platform can be added later without
// touching them.
namespace nawah {

class Platform {
public:
    virtual ~Platform() {}

    // Creates the window/surface and a GL ES 3 context, and makes it current.
    virtual bool Init() = 0;
    virtual void Shutdown() = 0;

    // Drains pending OS events. Returns false when the app has been asked to close.
    virtual bool PumpEvents() = 0;

    virtual void SwapBuffers() = 0;

    virtual int Width() const = 0;
    virtual int Height() const = 0;

    // Monotonic seconds. Used for the frame delta, never for absolute dates.
    virtual double TimeSeconds() const = 0;
};

// Implemented once per build in platform/PlatformFactory.cpp.
Platform* CreatePlatform();

} // namespace nawah

// Implemented in main.cpp. Every platform calls this once it has a context.
int RunEngine(nawah::Platform& platform);
