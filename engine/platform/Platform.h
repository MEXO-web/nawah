#pragma once
#include <vector>

// The platform layer is everything that knows about the operating system: a surface
// to draw on, a GL context, the event queue, the clock, and files. The renderer
// and the scene never call the OS directly, so a second platform can be added
// later without touching them.
namespace nawah {

// What the player wants this frame, already reduced to numbers the engine
// understands. Every platform fills this its own way: keys and a mouse in a
// browser, a touch screen on a phone, a script in the offscreen renderer.
struct Input {
    float moveForward = 0.0f;   // -1 back, +1 forward
    float moveRight = 0.0f;     // -1 left, +1 right
    float moveUp = 0.0f;        // -1 down, +1 up
    float lookDeltaX = 0.0f;    // pixels turned since the last frame
    float lookDeltaY = 0.0f;
    bool sprint = false;
    bool recenter = false;      // put the camera back where the scene says
};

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

    // Added when the engine learned to load a model: reading a file is an OS job.
    // A platform that cannot read files says so, and the engine reports it.
    virtual bool LoadFile(const char* path, std::vector<unsigned char>* out) {
        (void)path; (void)out;
        return false;
    }

    // True when TimeSeconds is a scripted clock rather than the wall clock. A
    // camera path then plays from absolute time, so a frame sequence can start
    // anywhere in the move.
    virtual bool HasScriptedTime() const { return false; }

    // The input collected since the last frame.
    virtual const Input& GetInput() const {
        static const Input kIdle;
        return kIdle;
    }
};

// Implemented once per build in platform/PlatformFactory.cpp.
Platform* CreatePlatform();

} // namespace nawah

// Implemented in main.cpp. Every platform calls this once it has a context.
int RunEngine(nawah::Platform& platform);
