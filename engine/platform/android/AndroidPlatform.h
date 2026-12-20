#pragma once
#include "../Platform.h"
#include <EGL/egl.h>
#include <cstdint>
#include <vector>

struct android_app;
struct ANativeWindow;
struct AAssetManager;
struct AInputEvent;

namespace nawah {

// Android implementation: an EGL window surface over the native window that the
// activity hands us, an OpenGL ES 3 context on it, input from the touch screen,
// and files from the APK's assets.
class AndroidPlatform : public Platform {
public:
    explicit AndroidPlatform(android_app* app);
    ~AndroidPlatform() override;

    bool Init() override;
    void Shutdown() override;
    bool PumpEvents() override;
    void SwapBuffers() override;

    int Width() const override { return width_; }
    int Height() const override { return height_; }
    double TimeSeconds() const override;

    // The scene and the .glb files are packed into the APK under assets/, so the
    // engine reads them through the asset manager. A file that is really not
    // there returns false; anything the asset manager can open is read whole.
    bool LoadFile(const char* path, std::vector<unsigned char>* out) override;

    // One finger looks, two fingers drive, exactly as the web build does it.
    const Input& GetInput() const override;

private:
    bool CreateContext();
    void DestroyContext();
    void HandleCommand(int32_t cmd);
    void HandleInput(AInputEvent* event);
    void UpdateSize();

    android_app* app_;
    ANativeWindow* window_;
    EGLDisplay display_;
    EGLSurface surface_;
    EGLContext context_;
    AAssetManager* assets_;
    int width_;
    int height_;

    // Input is accumulated by the event callbacks and handed to the engine once
    // per frame, then cleared: the deltas are what happened since the last frame,
    // not since the app started.
    mutable Input input_;
    mutable Input frameInput_;
    float lastX_;
    float lastY_;
    float lastMiddleY_;
    int touches_;
};

} // namespace nawah
